// Device subsystem: independent D3D12 implementation.
#include "renderer_private.hpp"
#include <d3d12sdklayers.h>
#include "../shared/fog/height_fog.hpp"
namespace northstarcpp::render::d3d12::detail {
RendererState::RendererState(HWND window,bool software):hwnd(window){
        height_fog_density=
            northstarcpp::render::height_fog_density_from_environment();
        if(!IsWindow(hwnd)) throw std::runtime_error("Invalid D3D12 HWND");
        if(software)sun_shadow_resolution=256;
        // Set NORTHSTARCPP_DISABLE_FXAA=1 for pixel-perfect output / A-B QA.
        char disable_fxaa[4]{};
        fxaa_enabled=!(GetEnvironmentVariableA("NORTHSTARCPP_DISABLE_FXAA",
            disable_fxaa,sizeof(disable_fxaa))>0 && disable_fxaa[0]=='1');
        char enable_bloom[8]{};
        bloom_enabled=GetEnvironmentVariableA("NORTHSTARCPP_ENABLE_BLOOM",
            enable_bloom,sizeof(enable_bloom))>0 && enable_bloom[0]=='1';
        char look_enabled[8]{};
        film_look_resources_requested=GetEnvironmentVariableA(
            "NORTHSTARCPP_ENABLE_POSTFX_LOOK",look_enabled,sizeof(look_enabled))>0 &&
            look_enabled[0]=='1';
        char enable_hdr[8]{};
        hdr_enabled=GetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HDR",
            enable_hdr,sizeof(enable_hdr))>0 && enable_hdr[0]=='1';
        char enable_velocity[8]{};
        velocity_enabled=hdr_enabled&&
            GetEnvironmentVariableA("NORTHSTARCPP_ENABLE_D3D12_VELOCITY",
                enable_velocity,sizeof(enable_velocity))>0 &&
            enable_velocity[0]=='1'&&enable_velocity[1]==0;
        char enable_aliasing[8]{};
        transient_aliasing_enabled=bloom_enabled &&
            GetEnvironmentVariableA("NORTHSTARCPP_ENABLE_TRANSIENT_ALIASING",
                enable_aliasing,sizeof(enable_aliasing))>0 &&
            enable_aliasing[0]=='1';
        char enable_shadows[8]{};
        // Gameplay defaults: shadows are active unless explicitly disabled.
        // The existing QA fixture opts out with NORTHSTARCPP_ENABLE_SHADOWS=0.
        const DWORD shadow_setting=GetEnvironmentVariableA(
            "NORTHSTARCPP_ENABLE_SHADOWS",enable_shadows,sizeof(enable_shadows));
        shadows_enabled=shadow_setting==0 ||
            (shadow_setting==1 && enable_shadows[0]=='1');
        pcss_settings=northstarcpp::render::load_pcss_settings();
        pcss_enabled=shadows_enabled && pcss_settings.enabled;
        std::fprintf(stderr,
            "[INFO] [render.d3d12.shadow] CSM=%s PCSS=%s quality=%d "
            "sun_radius=%.2fdeg max_filter=%.1fpx\n",
            shadows_enabled?"on":"off",pcss_enabled?"on":"off",
            pcss_settings.quality,double(pcss_settings.angular_radius_degrees),
            double(pcss_settings.max_filter_radius_texels));
        // Experimental eight-tap ambient depth occlusion; opt in for QA.
        char gbuffer_version[8]{};
        gbuffer_v2=GetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_VERSION",
            gbuffer_version,sizeof(gbuffer_version))>0 &&
            gbuffer_version[0]=='2' && gbuffer_version[1]=='\0';
        char normal_format_env[8]{};
        gbuffer_normal_snorm8=GetEnvironmentVariableA("NORTHSTARCPP_GBUFFER_NORMAL_SNORM8",normal_format_env,sizeof(normal_format_env))==1 && normal_format_env[0]=='1';
        char enable_ssao[4]{};
        ssao_enabled=GetEnvironmentVariableA("NORTHSTARCPP_ENABLE_SSAO",
            enable_ssao,sizeof(enable_ssao))>0 &&
            enable_ssao[0]=='1';
        // Inspect packed GBuffer channels through the existing deferred
        // pass, without allocating another MRT or stalling GPU readback.
        char debug_mode[24]{};
        DWORD const debug_length=GetEnvironmentVariableA(
            "NORTHSTARCPP_GBUFFER_DEBUG",debug_mode,sizeof(debug_mode));
        if(debug_length>0 && debug_length<sizeof(debug_mode)) {
            gbuffer_debug_mode=static_cast<unsigned>(
                northstarcpp::render::parse_gbuffer_debug(debug_mode));
            if(gbuffer_debug_mode>=9 && gbuffer_debug_mode<=11 && !gbuffer_v2)
                throw std::invalid_argument(
                    "GBuffer auxiliary debug requires NORTHSTARCPP_GBUFFER_VERSION=2");
        }
        if(std::getenv("NORTHSTARCPP_D3D12_DEBUG")){
            ComPtr<ID3D12Debug> debug;
            if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))){debug->EnableDebugLayer();std::fprintf(stderr,"D3D12 debug enabled\n");}
            else std::fprintf(stderr,"D3D12 debug unavailable\n");
        }
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"Create DXGI");
        if(software) {
            ComPtr<IDXGIAdapter> warp;
            check(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"Get WARP adapter");
            check(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,
                IID_PPV_ARGS(&device)),"Create WARP D3D12");
        } else {
            for(UINT i=0;;++i) {
                ComPtr<IDXGIAdapter1> adapter;
                if(factory->EnumAdapters1(i,&adapter)==DXGI_ERROR_NOT_FOUND) break;
                DXGI_ADAPTER_DESC1 info{};adapter->GetDesc1(&info);
                if(info.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
                if(SUCCEEDED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,
                    IID_PPV_ARGS(&device))))break;
            }
            if(!device)throw std::runtime_error("D3D12 hardware unavailable");
        }
        D3D12_COMMAND_QUEUE_DESC queue_desc{};
        queue_desc.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(device->CreateCommandQueue(&queue_desc,IID_PPV_ARGS(&queue)),"Create queue");
        // Optional GPU timings do not block backend initialization if the
        // adapter cannot expose timestamp queries. This is intentionally
        // separate from the CPU+Present/vsync stress measurements.
        if(SUCCEEDED(queue->GetTimestampFrequency(&timestamp_frequency)) &&
            timestamp_frequency!=0) {
            D3D12_QUERY_HEAP_DESC desc{};
            desc.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
            desc.Count=timestamp_count;
            if(SUCCEEDED(device->CreateQueryHeap(&desc,
                IID_PPV_ARGS(&timestamp_heap)))) {
                auto readback=heap(D3D12_HEAP_TYPE_READBACK);
                auto bytes=memory(timestamp_count*sizeof(UINT64));
                if(FAILED(device->CreateCommittedResource(&readback,
                    D3D12_HEAP_FLAG_NONE,&bytes,D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr,IID_PPV_ARGS(&timestamp_readback))))
                    timestamp_heap.Reset();
            }
        }
        // Material timing is a debug-only, fixed-capacity query pool.
        // It is deliberately independent from the five frame-pass queries.
        if(auto const* enabled=std::getenv("NORTHSTARCPP_MATERIAL_TIMING");
           enabled && enabled[0]=='1' && enabled[1]=='\0' &&
           timestamp_frequency) {
            D3D12_QUERY_HEAP_DESC scope_desc{};
            scope_desc.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
            scope_desc.Count=2u*NORTHSTARCPP_MATERIAL_TIMING_MAX_SCOPES;
            if(SUCCEEDED(device->CreateQueryHeap(&scope_desc,
                IID_PPV_ARGS(&material_timing_heap)))) {
                auto readback=heap(D3D12_HEAP_TYPE_READBACK);
                auto bytes=memory(
                    UINT64(scope_desc.Count)*sizeof(UINT64));
                if(FAILED(device->CreateCommittedResource(
                    &readback,D3D12_HEAP_FLAG_NONE,&bytes,
                    D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
                    IID_PPV_ARGS(&material_timing_readback))))
                    material_timing_heap.Reset();
            }
        }
        check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_PPV_ARGS(&allocator)),"Create allocator");
        check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
            allocator.Get(),nullptr,IID_PPV_ARGS(&commands)),"Create commands");
        check(commands->Close(),"Close initial commands");
        check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"Create fence");
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!event)throw std::runtime_error("Create D3D12 fence event");
        D3D12_DESCRIPTOR_HEAP_DESC dh{};
        dh.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;dh.NumDescriptors=buffer_count;
        check(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&rtvs)),"Create RTV heap");
        stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dh.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;dh.NumDescriptors=2;
        check(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&dsvs)),"Create DSV heap");
        D3D12_ROOT_PARAMETER root_param{};
        root_param.ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        root_param.Descriptor.ShaderRegister=0;
        root_param.ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_ROOT_SIGNATURE_DESC root{};
        root.NumParameters=1;root.pParameters=&root_param;
        root.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> binary,error;
        check(D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,
            &binary,&error),"Serialize root signature");
        check(device->CreateRootSignature(0,binary->GetBufferPointer(),binary->GetBufferSize(),
            IID_PPV_ARGS(&signature)),"Create root signature");
        auto vs=compile("vs"),ps=compile("ps");
        D3D12_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,x),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,r),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature=signature.Get();
        pso.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        pso.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        pso.InputLayout={elements,2};pso.SampleMask=UINT_MAX;pso.SampleDesc.Count=1;
        pso.NumRenderTargets=1;pso.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        pso.DSVFormat=DXGI_FORMAT_D32_FLOAT;
        pso.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        pso.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        pso.RasterizerState.DepthClipEnable=TRUE;
        pso.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        pso.DepthStencilState.DepthEnable=TRUE;
        pso.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
        pso.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
        pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        // Analytic grid is a fullscreen triangle using SV_VertexID.
        // Its own root signature isolates pixel constants from world PSOs.
        D3D12_ROOT_PARAMETER grid_params[3]{};
        grid_params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        grid_params[0].Descriptor.ShaderRegister=0;
        grid_params[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        grid_params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        grid_params[1].Descriptor.ShaderRegister=1;
        grid_params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_DESCRIPTOR_RANGE history_range{};
        history_range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        history_range.NumDescriptors=1;
        history_range.BaseShaderRegister=0;
        grid_params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        grid_params[2].DescriptorTable.NumDescriptorRanges=1;
        grid_params[2].DescriptorTable.pDescriptorRanges=&history_range;
        grid_params[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC history_sampler{};
        history_sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        history_sampler.AddressU=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        history_sampler.AddressV=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        history_sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        history_sampler.MaxLOD=D3D12_FLOAT32_MAX;
        history_sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        history_sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC grid_root{};
        grid_root.NumParameters=3;
        grid_root.pParameters=grid_params;
        grid_root.NumStaticSamplers=1;
        grid_root.pStaticSamplers=&history_sampler;
        grid_root.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        binary.Reset();error.Reset();
        check(D3D12SerializeRootSignature(&grid_root,D3D_ROOT_SIGNATURE_VERSION_1,
            &binary,&error),"Serialize analytic grid root");
        check(device->CreateRootSignature(0,binary->GetBufferPointer(),
            binary->GetBufferSize(),IID_PPV_ARGS(&grid_signature)),
            "Create analytic grid root");
        auto grid_vs=compile_editor_grid("grid_vs","vs_5_0");
        auto grid_ps=compile_editor_grid("grid_composite_ps","ps_5_0");
        auto grid_temporal_ps=compile_editor_grid("grid_temporal_ps","ps_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC grid_pso=pso;
        grid_pso.pRootSignature=grid_signature.Get();
        grid_pso.VS={grid_vs->GetBufferPointer(),grid_vs->GetBufferSize()};
        grid_pso.PS={grid_ps->GetBufferPointer(),grid_ps->GetBufferSize()};
        grid_pso.InputLayout={nullptr,0};
        grid_pso.DepthStencilState.DepthEnable=FALSE;
        grid_pso.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        auto& grid_blend=grid_pso.BlendState.RenderTarget[0];
        grid_blend.BlendEnable=TRUE;
        grid_blend.SrcBlend=D3D12_BLEND_SRC_ALPHA;
        grid_blend.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        grid_blend.BlendOp=D3D12_BLEND_OP_ADD;
        grid_blend.SrcBlendAlpha=D3D12_BLEND_ONE;
        grid_blend.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
        grid_blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        check(device->CreateGraphicsPipelineState(&grid_pso,
            IID_PPV_ARGS(&grid_pipeline)),"Create analytic D3D12 grid PSO");
        if(hdr_enabled) {
            grid_pso.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
            check(device->CreateGraphicsPipelineState(&grid_pso,
                IID_PPV_ARGS(&grid_hdr_pipeline)),"Create HDR analytic grid PSO");
        }
        // History writes full RGBA coverage without blending. Composition
        // alone blends against the scene; no scene color enters TAA memory.
        D3D12_GRAPHICS_PIPELINE_STATE_DESC temporal_pso=grid_pso;
        temporal_pso.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        temporal_pso.PS={grid_temporal_ps->GetBufferPointer(),
                         grid_temporal_ps->GetBufferSize()};
        temporal_pso.BlendState.RenderTarget[0].BlendEnable=FALSE;
        check(device->CreateGraphicsPipelineState(&temporal_pso,
            IID_PPV_ARGS(&grid_temporal_pipeline)),
            "Create grid-only temporal accumulation PSO");
        D3D12_DESCRIPTOR_HEAP_DESC grid_heaps{};
        grid_heaps.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        grid_heaps.NumDescriptors=2;
        check(device->CreateDescriptorHeap(&grid_heaps,
            IID_PPV_ARGS(&grid_history_rtvs)),
            "Create grid history RTV heap");
        grid_rtv_stride=device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        grid_heaps.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        grid_heaps.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&grid_heaps,
            IID_PPV_ARGS(&grid_history_srvs)),
            "Create grid history SRV heap");
        grid_srv_stride=device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        check(device->CreateGraphicsPipelineState(&pso,IID_PPV_ARGS(&triangles)),
            "Create D3D12 triangles PSO");
        auto gbuffer_ps=compile(gbuffer_v2?"ps_gbuffer_v2":"ps_gbuffer");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC geometry_pso=pso;
        geometry_pso.PS={gbuffer_ps->GetBufferPointer(),gbuffer_ps->GetBufferSize()};
        geometry_pso.NumRenderTargets=gbuffer_v2?4:3;
        geometry_pso.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        geometry_pso.RTVFormats[1]=gbuffer_normal_snorm8?DXGI_FORMAT_R8G8B8A8_SNORM:DXGI_FORMAT_R16G16B16A16_FLOAT;
        geometry_pso.RTVFormats[2]=DXGI_FORMAT_R16G16B16A16_FLOAT;
        geometry_pso.RTVFormats[3]=gbuffer_v2?DXGI_FORMAT_R8G8B8A8_UNORM:DXGI_FORMAT_UNKNOWN;
        for(UINT i=0;i<(gbuffer_v2?4u:3u);++i)
            geometry_pso.BlendState.RenderTarget[i].RenderTargetWriteMask=
                D3D12_COLOR_WRITE_ENABLE_ALL;
        check(device->CreateGraphicsPipelineState(&geometry_pso,
            IID_PPV_ARGS(&gbuffer_triangles)),
            "Create deferred opaque geometry pipeline");
        pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
        check(device->CreateGraphicsPipelineState(&pso,IID_PPV_ARGS(&lines)),
            "Create D3D12 lines PSO");
        if(hdr_enabled) {
            auto hdr_pso=pso;
            hdr_pso.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
            check(device->CreateGraphicsPipelineState(&hdr_pso,
                IID_PPV_ARGS(&hdr_lines)),"Create HDR debug-line PSO");
        }
        pso.DepthStencilState.DepthEnable=FALSE;
        pso.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        check(device->CreateGraphicsPipelineState(&pso,IID_PPV_ARGS(&hud_triangles_pso)),
            "Create HUD triangle PSO");
        pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
        check(device->CreateGraphicsPipelineState(&pso,IID_PPV_ARGS(&hud_lines_pso)),
            "Create HUD line PSO");
        // First-class authored material root: camera b0, parameters b1,
        // five independent UV textures at t0..t4 with a static wrap sampler.
        D3D12_ROOT_PARAMETER mat_params[3]{};
        mat_params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        mat_params[0].Descriptor.ShaderRegister=0;
        mat_params[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        mat_params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        mat_params[1].Descriptor.ShaderRegister=1;
        mat_params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        D3D12_DESCRIPTOR_RANGE mat_range{};
        mat_range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        mat_range.NumDescriptors=5;
        mat_range.BaseShaderRegister=0;
        mat_params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        mat_params[2].DescriptorTable.NumDescriptorRanges=1;
        mat_params[2].DescriptorTable.pDescriptorRanges=&mat_range;
        mat_params[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC mat_sampler{};
        mat_sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        mat_sampler.AddressU=mat_sampler.AddressV=mat_sampler.AddressW=
            D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        mat_sampler.MaxLOD=D3D12_FLOAT32_MAX;
        mat_sampler.MaxAnisotropy=1;
        mat_sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        mat_sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC material_root{};
        material_root.NumParameters=3;
        material_root.pParameters=mat_params;
        material_root.NumStaticSamplers=1;
        material_root.pStaticSamplers=&mat_sampler;
        material_root.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        binary.Reset();error.Reset();
        check(D3D12SerializeRootSignature(&material_root,D3D_ROOT_SIGNATURE_VERSION_1,
            &binary,&error),"Serialize authored material root");
        check(device->CreateRootSignature(0,binary->GetBufferPointer(),binary->GetBufferSize(),
            IID_PPV_ARGS(&material_signature)),"Create authored material root signature");
        auto mat_vs=compile_authored_material("material_vs","vs_5_0");
        auto mat_ps=gbuffer_v2?
            compile_material_variant(
                std::string("#define NS_GBUFFER_V2 1\n")+authored_material_shader,
                "material_gbuffer_ps","ps_5_0"):
            compile_authored_material("material_gbuffer_ps","ps_5_0");
        D3D12_INPUT_ELEMENT_DESC material_elements[]{
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(NorthStarMaterialVertex,x),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(NorthStarMaterialVertex,nx),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(NorthStarMaterialVertex,u),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC material_pso=pso;
        material_pso.pRootSignature=material_signature.Get();
        material_pso.VS={mat_vs->GetBufferPointer(),mat_vs->GetBufferSize()};
        material_pso.PS={mat_ps->GetBufferPointer(),mat_ps->GetBufferSize()};
        material_pso.InputLayout={material_elements,3};
        material_pso.DepthStencilState.DepthEnable=TRUE;
        material_pso.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
        material_pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        // Only authored materials are deferred. Existing world/sky/HUD passes
        // remain direct-to-backbuffer and share the depth buffer.
        material_pso.NumRenderTargets=gbuffer_v2?4:3;
        material_pso.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        material_pso.RTVFormats[1]=gbuffer_normal_snorm8?DXGI_FORMAT_R8G8B8A8_SNORM:DXGI_FORMAT_R16G16B16A16_FLOAT;
        material_pso.RTVFormats[2]=DXGI_FORMAT_R16G16B16A16_FLOAT;
        material_pso.RTVFormats[3]=gbuffer_v2?DXGI_FORMAT_R8G8B8A8_UNORM:DXGI_FORMAT_UNKNOWN;
        for(UINT i=0;i<(gbuffer_v2?4u:3u);++i)
            material_pso.BlendState.RenderTarget[i].RenderTargetWriteMask=
                D3D12_COLOR_WRITE_ENABLE_ALL;
        check(device->CreateGraphicsPipelineState(&material_pso,
            IID_PPV_ARGS(&material_pipeline)),"Create authored PBR pipeline");
        // A second vertex shader reads a GPU-resident local-space indexed
        // mesh and transforms it with a 64-byte instance constant.
        auto rigid_vs=compile_material_variant(
            std::string("#define NS_GPU_RIGID 1\n")+authored_material_shader,
            "material_vs","vs_5_0");
        auto rigid_pso=material_pso;
        rigid_pso.VS={rigid_vs->GetBufferPointer(),rigid_vs->GetBufferSize()};
        check(device->CreateGraphicsPipelineState(&rigid_pso,
            IID_PPV_ARGS(&rigid_material_pipeline)),
            "Create indexed rigid PBR pipeline");
        rigid_pso.NumRenderTargets=0;
        for(auto& format:rigid_pso.RTVFormats)format=DXGI_FORMAT_UNKNOWN;
        rigid_pso.BlendState.RenderTarget[0].RenderTargetWriteMask=0;
        rigid_pso.PS={nullptr,0};
        rigid_pso.DSVFormat=DXGI_FORMAT_D32_FLOAT;
        rigid_pso.RasterizerState.DepthBias=1200;
        rigid_pso.RasterizerState.SlopeScaledDepthBias=1.5f;
        check(device->CreateGraphicsPipelineState(&rigid_pso,
            IID_PPV_ARGS(&rigid_shadow_pipeline)),
            "Create indexed rigid shadow pipeline");
        // True indexed GPU instancing uses the existing material pixel shader
        // but a separate VS/RSV root signature with t5 as a vertex root SRV.
        // No changes to non-instanced materials, transparencies, or skinning.
        D3D12_ROOT_PARAMETER instanced_params[4]{};
        std::copy(std::begin(mat_params),std::end(mat_params),
                  std::begin(instanced_params));
        instanced_params[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        instanced_params[3].Descriptor.ShaderRegister=5;
        instanced_params[3].Descriptor.RegisterSpace=0;
        instanced_params[3].ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
        auto instanced_root=material_root;
        instanced_root.NumParameters=4;
        instanced_root.pParameters=instanced_params;
        binary.Reset();error.Reset();
        check(D3D12SerializeRootSignature(&instanced_root,
            D3D_ROOT_SIGNATURE_VERSION_1,&binary,&error),
            "Serialize indexed rigid instancing root");
        check(device->CreateRootSignature(0,binary->GetBufferPointer(),
            binary->GetBufferSize(),
            IID_PPV_ARGS(&rigid_instanced_signature)),
            "Create indexed rigid instancing root");
        auto instanced_vs=compile_material_variant(
            std::string("#define NS_GPU_RIGID_INSTANCED 1\n")+
                authored_material_shader,
            "material_instanced_vs","vs_5_0");
        auto instanced_pso=rigid_pso;
        instanced_pso.pRootSignature=rigid_instanced_signature.Get();
        instanced_pso.VS={instanced_vs->GetBufferPointer(),
                          instanced_vs->GetBufferSize()};
        // Shadow-free pixel stage is restored first for the GBuffer variant.
        instanced_pso.NumRenderTargets=material_pso.NumRenderTargets;
        instanced_pso.RTVFormats[0]=material_pso.RTVFormats[0];
        instanced_pso.RTVFormats[1]=material_pso.RTVFormats[1];
        instanced_pso.RTVFormats[2]=material_pso.RTVFormats[2];
        instanced_pso.RTVFormats[3]=material_pso.RTVFormats[3];
        instanced_pso.PS=material_pso.PS;
        instanced_pso.RasterizerState.DepthBias=material_pso.RasterizerState.DepthBias;
        instanced_pso.RasterizerState.SlopeScaledDepthBias=
            material_pso.RasterizerState.SlopeScaledDepthBias;
        for(UINT i=0;i<instanced_pso.NumRenderTargets;++i)
            instanced_pso.BlendState.RenderTarget[i].RenderTargetWriteMask=
                D3D12_COLOR_WRITE_ENABLE_ALL;
        check(device->CreateGraphicsPipelineState(&instanced_pso,
            IID_PPV_ARGS(&rigid_instanced_material_pipeline)),
            "Create indexed GPU instancing GBuffer pipeline");
        instanced_pso.NumRenderTargets=0;
        for(auto& format:instanced_pso.RTVFormats)
            format=DXGI_FORMAT_UNKNOWN;
        instanced_pso.PS={nullptr,0};
        instanced_pso.RasterizerState.DepthBias=1200;
        instanced_pso.RasterizerState.SlopeScaledDepthBias=1.5f;
        check(device->CreateGraphicsPipelineState(&instanced_pso,
            IID_PPV_ARGS(&rigid_instanced_shadow_pipeline)),
            "Create indexed GPU instancing CSM pipeline");
        // Native multilayer rigid pipeline: t6..t11 are six independent
        // Texture2DArray resources, t12 is the per-instance LayerParams SRV.
        // The indexed mesh remains immutable, and SV_InstanceID selects
        // tint/UV/roughness/mask without a per-instance draw call.
        D3D12_ROOT_PARAMETER layered_root_params[6]{};
        std::copy(std::begin(instanced_params),std::end(instanced_params),
                  std::begin(layered_root_params));
        D3D12_DESCRIPTOR_RANGE layered_range{};
        layered_range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        layered_range.NumDescriptors=6;
        layered_range.BaseShaderRegister=6;
        layered_root_params[4].ParameterType=
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        layered_root_params[4].DescriptorTable.NumDescriptorRanges=1;
        layered_root_params[4].DescriptorTable.pDescriptorRanges=&layered_range;
        layered_root_params[4].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        layered_root_params[5].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        layered_root_params[5].Descriptor.ShaderRegister=12;
        layered_root_params[5].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        auto layered_root=instanced_root;
        layered_root.NumParameters=6;
        layered_root.pParameters=layered_root_params;
        binary.Reset();error.Reset();
        check(D3D12SerializeRootSignature(&layered_root,
            D3D_ROOT_SIGNATURE_VERSION_1,&binary,&error),
            "Serialize native layered rigid root");
        check(device->CreateRootSignature(0,binary->GetBufferPointer(),
            binary->GetBufferSize(),
            IID_PPV_ARGS(&layered_rigid_signature)),
            "Create native layered rigid root");
        std::string const layered_shader=
            std::string("#define NS_GPU_RIGID_INSTANCED 1\n")+
            "#define NS_GPU_LAYERED 1\n"+
            (gbuffer_v2?std::string("#define NS_GBUFFER_V2 1\n"):std::string())+
            authored_material_shader;
        auto layer_vs=compile_material_variant(layered_shader,
            "material_instanced_vs","vs_5_0");
        auto layer_ps=compile_material_variant(layered_shader,
            "material_gbuffer_ps","ps_5_0");
        auto layer_pso=material_pso;
        layer_pso.pRootSignature=layered_rigid_signature.Get();
        layer_pso.VS={layer_vs->GetBufferPointer(),layer_vs->GetBufferSize()};
        layer_pso.PS={layer_ps->GetBufferPointer(),layer_ps->GetBufferSize()};
        check(device->CreateGraphicsPipelineState(&layer_pso,
            IID_PPV_ARGS(&layered_rigid_pipeline)),
            "Create native GPU layered GBuffer pipeline");
        auto layer_shadow_pso=instanced_pso;
        layer_shadow_pso.pRootSignature=layered_rigid_signature.Get();
        layer_shadow_pso.VS={layer_vs->GetBufferPointer(),layer_vs->GetBufferSize()};
        check(device->CreateGraphicsPipelineState(&layer_shadow_pso,
            IID_PPV_ARGS(&layered_rigid_shadow_pipeline)),
            "Create native GPU layered shadow pipeline");
        D3D12_DESCRIPTOR_HEAP_DESC material_heap{};
        material_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        material_heap.NumDescriptors=static_cast<UINT>(material_batch_capacity*5u);
        material_heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&material_heap,
            IID_PPV_ARGS(&material_srv_heap)),"Create material SRV descriptor heap");
        material_descriptor_increment=device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        // Deferred full-screen resolve: one camera CBV and four SRVs
        // (albedo, packed normal/roughness, emissive/metallic and depth).
        D3D12_ROOT_PARAMETER deferred_params[2]{};
        deferred_params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        deferred_params[0].Descriptor.ShaderRegister=0;
        deferred_params[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_DESCRIPTOR_RANGE deferred_range{};
        deferred_range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        deferred_range.NumDescriptors=8;
        deferred_range.BaseShaderRegister=0;
        deferred_params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        deferred_params[1].DescriptorTable.NumDescriptorRanges=1;
        deferred_params[1].DescriptorTable.pDescriptorRanges=&deferred_range;
        deferred_params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC deferred_root{};
        deferred_root.NumParameters=2;
        deferred_root.pParameters=deferred_params;
        deferred_root.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        binary.Reset();error.Reset();
        check(D3D12SerializeRootSignature(&deferred_root,D3D_ROOT_SIGNATURE_VERSION_1,
            &binary,&error),"Serialize deferred resolve root");
        check(device->CreateRootSignature(0,binary->GetBufferPointer(),binary->GetBufferSize(),
            IID_PPV_ARGS(&deferred_signature)),"Create deferred resolve root");
        auto resolve_vs=compile_deferred("deferred_vs","vs_5_0");
        auto resolve_ps=compile_deferred("deferred_ps","ps_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC resolve_pso=pso;
        resolve_pso.pRootSignature=deferred_signature.Get();
        resolve_pso.VS={resolve_vs->GetBufferPointer(),resolve_vs->GetBufferSize()};
        resolve_pso.PS={resolve_ps->GetBufferPointer(),resolve_ps->GetBufferSize()};
        resolve_pso.InputLayout={nullptr,0};
        resolve_pso.DepthStencilState.DepthEnable=FALSE;
        resolve_pso.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        resolve_pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        check(device->CreateGraphicsPipelineState(&resolve_pso,
            IID_PPV_ARGS(&deferred_pipeline)),"Create deferred lighting PSO");
        if(velocity_enabled) {
            auto motion_vs=compile_motion("motion_vs","vs_5_0");
            auto motion_ps=compile_motion("motion_ps","ps_5_0");
            D3D12_GRAPHICS_PIPELINE_STATE_DESC motion_pso=resolve_pso;
            motion_pso.VS={motion_vs->GetBufferPointer(),
                           motion_vs->GetBufferSize()};
            motion_pso.PS={motion_ps->GetBufferPointer(),
                           motion_ps->GetBufferSize()};
            motion_pso.RTVFormats[0]=DXGI_FORMAT_R16G16_FLOAT;
            check(device->CreateGraphicsPipelineState(
                &motion_pso,IID_PPV_ARGS(&motion_pipeline)),
                "Create D3D12 RG16F camera motion PSO");
            D3D12_DESCRIPTOR_HEAP_DESC motion_heap{};
            motion_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            motion_heap.NumDescriptors=1;
            check(device->CreateDescriptorHeap(
                &motion_heap,IID_PPV_ARGS(&motion_rtv_heap)),
                "Create D3D12 velocity RTV heap");
            auto upload=heap(D3D12_HEAP_TYPE_UPLOAD);
            auto constants=memory(256);
            check(device->CreateCommittedResource(
                &upload,D3D12_HEAP_FLAG_NONE,&constants,
                D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
                IID_PPV_ARGS(&motion_constants)),
                "Create D3D12 motion camera upload");
            check(motion_constants->Map(0,nullptr,
                reinterpret_cast<void**>(&motion_constant_data)),
                "Map D3D12 motion camera");
        }
        if(hdr_enabled) {
            resolve_pso.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
            check(device->CreateGraphicsPipelineState(&resolve_pso,
                IID_PPV_ARGS(&hdr_deferred_pipeline)),"Create HDR deferred lighting PSO");
        }
        D3D12_DESCRIPTOR_HEAP_DESC deferred_heap{};
        deferred_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        deferred_heap.NumDescriptors=4;
        check(device->CreateDescriptorHeap(&deferred_heap,
            IID_PPV_ARGS(&deferred_rtvs)),"Create deferred RTV heap");
        deferred_rtv_stride=device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        deferred_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        deferred_heap.NumDescriptors=8;
        deferred_heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&deferred_heap,
            IID_PPV_ARGS(&deferred_srvs)),"Create deferred SRV heap");
        // Reserve t7 for G-buffer v2 without shifting depth, light, or shadow slots.
        // Initialize the superset descriptor table for legacy v1 as well.
        D3D12_SHADER_RESOURCE_VIEW_DESC neutral_aux{};
        neutral_aux.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        neutral_aux.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        neutral_aux.Texture2D.MipLevels=1;
        neutral_aux.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        auto neutral_slot=deferred_srvs->GetCPUDescriptorHandleForHeapStart();
        neutral_slot.ptr+=UINT64(7)*device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        device->CreateShaderResourceView(nullptr,&neutral_aux,neutral_slot);
        deferred_srv_stride=device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        // First directional shadow region. Its resource is independent of
        // swapchain resize; in the disabled mode t6 is a valid null SRV.
        D3D12_SHADER_RESOURCE_VIEW_DESC sun_shadow_srv{};
        sun_shadow_srv.Format=DXGI_FORMAT_R32_FLOAT;
        sun_shadow_srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sun_shadow_srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        sun_shadow_srv.Texture2DArray.MipLevels=1;
        sun_shadow_srv.Texture2DArray.ArraySize=cascade_count;
        auto shadow_srv_handle=deferred_srvs->GetCPUDescriptorHandleForHeapStart();
        shadow_srv_handle.ptr+=UINT64(6)*deferred_srv_stride;
        if(shadows_enabled) {
            auto shadow_vs=compile_shadow("shadow_vs","vs_5_0");
            D3D12_INPUT_ELEMENT_DESC shadow_vertex_element[]{
                {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,
                    D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
            D3D12_GRAPHICS_PIPELINE_STATE_DESC shadow_pso=pso;
            shadow_pso.VS={shadow_vs->GetBufferPointer(),shadow_vs->GetBufferSize()};
            shadow_pso.PS={nullptr,0};
            shadow_pso.InputLayout={shadow_vertex_element,1};
            shadow_pso.NumRenderTargets=0;
            for(auto& format:shadow_pso.RTVFormats)
                format=DXGI_FORMAT_UNKNOWN;
            shadow_pso.BlendState.RenderTarget[0].RenderTargetWriteMask=0;
            shadow_pso.DSVFormat=DXGI_FORMAT_D32_FLOAT;
            shadow_pso.DepthStencilState.DepthEnable=TRUE;
            shadow_pso.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
            shadow_pso.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
            shadow_pso.RasterizerState.DepthBias=1000;
            shadow_pso.RasterizerState.SlopeScaledDepthBias=1.2f;
            check(device->CreateGraphicsPipelineState(&shadow_pso,
                IID_PPV_ARGS(&shadow_geometry_pso)),"Create directional shadow PSO");
            // Vertex layout uses only POSITION; material vertex offsets match.
            shadow_material_pso=shadow_geometry_pso;
            D3D12_DESCRIPTOR_HEAP_DESC shadow_heap{};
            shadow_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
            shadow_heap.NumDescriptors=cascade_count;
            check(device->CreateDescriptorHeap(&shadow_heap,
                IID_PPV_ARGS(&sun_shadow_dsv_heap)),"Create sun shadow DSV heap");
            D3D12_RESOURCE_DESC shadow_desc{};
            shadow_desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            shadow_desc.Width=sun_shadow_resolution;
            shadow_desc.Height=sun_shadow_resolution;
            shadow_desc.DepthOrArraySize=cascade_count;
            shadow_desc.MipLevels=1;
            shadow_desc.Format=DXGI_FORMAT_R32_TYPELESS;
            shadow_desc.SampleDesc.Count=1;
            shadow_desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
            D3D12_CLEAR_VALUE shadow_clear{};
            shadow_clear.Format=DXGI_FORMAT_D32_FLOAT;
            shadow_clear.DepthStencil.Depth=1.f;
            auto default_heap=heap(D3D12_HEAP_TYPE_DEFAULT);
            check(device->CreateCommittedResource(&default_heap,D3D12_HEAP_FLAG_NONE,
                &shadow_desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                &shadow_clear,IID_PPV_ARGS(&sun_shadow_map)),
                "Create first directional shadow depth map");
            D3D12_DEPTH_STENCIL_VIEW_DESC shadow_dsv{};
            shadow_dsv.Format=DXGI_FORMAT_D32_FLOAT;
            shadow_dsv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
            shadow_dsv.Texture2DArray.ArraySize=1;
            shadow_dsv_stride=device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
            auto dsv_handle=sun_shadow_dsv_heap->GetCPUDescriptorHandleForHeapStart();
            for(UINT cascade=0;cascade<cascade_count;++cascade) {
                shadow_dsv.Texture2DArray.FirstArraySlice=cascade;
                device->CreateDepthStencilView(sun_shadow_map.Get(),&shadow_dsv,dsv_handle);
                dsv_handle.ptr+=shadow_dsv_stride;
            }
            device->CreateShaderResourceView(sun_shadow_map.Get(),&sun_shadow_srv,
                shadow_srv_handle);
        } else {
            device->CreateShaderResourceView(nullptr,&sun_shadow_srv,
                shadow_srv_handle);
        }
        if(postfx_enabled()) {
            // Dedicated screen-space AA follows 3D rendering, but precedes HUD.
            D3D12_ROOT_PARAMETER fxaa_params[2]{};
            fxaa_params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
            fxaa_params[0].Descriptor.ShaderRegister=0;
            fxaa_params[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_DESCRIPTOR_RANGE fxaa_range{};
            fxaa_range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            fxaa_range.NumDescriptors=3; // scene, bloom, exposure
            fxaa_range.BaseShaderRegister=0;
            fxaa_params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            fxaa_params[1].DescriptorTable.NumDescriptorRanges=1;
            fxaa_params[1].DescriptorTable.pDescriptorRanges=&fxaa_range;
            fxaa_params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_STATIC_SAMPLER_DESC fxaa_sampler{};
            fxaa_sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            fxaa_sampler.AddressU=fxaa_sampler.AddressV=fxaa_sampler.AddressW=
                D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            fxaa_sampler.MaxLOD=D3D12_FLOAT32_MAX;
            fxaa_sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
            fxaa_sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_ROOT_SIGNATURE_DESC fxaa_root{};
            fxaa_root.NumParameters=2;
            fxaa_root.pParameters=fxaa_params;
            fxaa_root.NumStaticSamplers=1;
            fxaa_root.pStaticSamplers=&fxaa_sampler;
            fxaa_root.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
            binary.Reset();error.Reset();
            check(D3D12SerializeRootSignature(&fxaa_root,D3D_ROOT_SIGNATURE_VERSION_1,
                &binary,&error),"Serialize FXAA root");
            check(device->CreateRootSignature(0,binary->GetBufferPointer(),binary->GetBufferSize(),
                IID_PPV_ARGS(&fxaa_signature)),"Create FXAA root");
            auto fxaa_vs=compile_fxaa("fxaa_vs","vs_5_0");
            auto fxaa_ps=compile_fxaa("fxaa_ps","ps_5_0");
            D3D12_GRAPHICS_PIPELINE_STATE_DESC fxaa_pso=pso;
            fxaa_pso.pRootSignature=fxaa_signature.Get();
            fxaa_pso.VS={fxaa_vs->GetBufferPointer(),fxaa_vs->GetBufferSize()};
            fxaa_pso.PS={fxaa_ps->GetBufferPointer(),fxaa_ps->GetBufferSize()};
            fxaa_pso.InputLayout={nullptr,0};
            fxaa_pso.DepthStencilState.DepthEnable=FALSE;
            fxaa_pso.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
            fxaa_pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            check(device->CreateGraphicsPipelineState(&fxaa_pso,
                IID_PPV_ARGS(&fxaa_pipeline)),"Create FXAA pipeline");
            if(bloom_enabled && !fxaa_enabled) {
                auto simple_ps=compile_fxaa("bloom_additive_ps","ps_5_0");
                D3D12_GRAPHICS_PIPELINE_STATE_DESC simple_pso=fxaa_pso;
                simple_pso.PS={simple_ps->GetBufferPointer(),simple_ps->GetBufferSize()};
                auto& blend=simple_pso.BlendState.RenderTarget[0];
                blend.BlendEnable=TRUE;
                blend.SrcBlend=D3D12_BLEND_ONE;
                blend.DestBlend=D3D12_BLEND_ONE;
                blend.BlendOp=D3D12_BLEND_OP_ADD;
                blend.SrcBlendAlpha=D3D12_BLEND_ZERO;
                blend.DestBlendAlpha=D3D12_BLEND_ONE;
                blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;
                check(device->CreateGraphicsPipelineState(&simple_pso,
                    IID_PPV_ARGS(&bloom_composite_pipeline)),
                    "Create additive bloom overlay pipeline");
            }
            if(bloom_enabled) {
                auto bloom_vs=compile_bloom("bloom_vs","vs_5_0");
                auto bloom_ps=compile_bloom("bloom_ps","ps_5_0");
                D3D12_GRAPHICS_PIPELINE_STATE_DESC bloom_pso=fxaa_pso;
                bloom_pso.VS={bloom_vs->GetBufferPointer(),bloom_vs->GetBufferSize()};
                bloom_pso.PS={bloom_ps->GetBufferPointer(),bloom_ps->GetBufferSize()};
                bloom_pso.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
                check(device->CreateGraphicsPipelineState(&bloom_pso,
                    IID_PPV_ARGS(&bloom_pipeline)),"Create quarter-res bloom pipeline");
            }
            D3D12_DESCRIPTOR_HEAP_DESC fxaa_heap{};
            fxaa_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            fxaa_heap.NumDescriptors=1;
            check(device->CreateDescriptorHeap(&fxaa_heap,
                IID_PPV_ARGS(&scene_rtv_heap)),"Create scene color RTV heap");
            if(bloom_enabled)
                check(device->CreateDescriptorHeap(&fxaa_heap,
                    IID_PPV_ARGS(&bloom_rtv_heap)),"Create bloom RTV heap");
            fxaa_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            fxaa_heap.NumDescriptors=3;
            fxaa_heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            check(device->CreateDescriptorHeap(&fxaa_heap,
                IID_PPV_ARGS(&scene_srv_heap)),"Create scene color SRV heap");
            if(hdr_enabled) {
                auto hdr_vs=compile_hdr("hdr_vs","vs_5_0");
                auto exposure_ps=compile_hdr("exposure_ps","ps_5_0");
                auto tonemap_ps=compile_hdr("hdr_tonemap_ps","ps_5_0");
                D3D12_GRAPHICS_PIPELINE_STATE_DESC hdr_pso=fxaa_pso;
                hdr_pso.VS={hdr_vs->GetBufferPointer(),hdr_vs->GetBufferSize()};
                hdr_pso.PS={exposure_ps->GetBufferPointer(),exposure_ps->GetBufferSize()};
                hdr_pso.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
                check(device->CreateGraphicsPipelineState(&hdr_pso,
                    IID_PPV_ARGS(&hdr_exposure_pipeline)),
                    "Create HDR log-exposure pipeline");
                hdr_pso.PS={tonemap_ps->GetBufferPointer(),tonemap_ps->GetBufferSize()};
                hdr_pso.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
                check(device->CreateGraphicsPipelineState(&hdr_pso,
                    IID_PPV_ARGS(&hdr_tonemap_pipeline)),
                    "Create ACES SDR tonemapping pipeline");
                D3D12_DESCRIPTOR_HEAP_DESC hdr_heap{};
                hdr_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
                hdr_heap.NumDescriptors=1;
                check(device->CreateDescriptorHeap(&hdr_heap,
                    IID_PPV_ARGS(&hdr_rtv_heap)),"Create HDR scene RTV heap");
                hdr_heap.NumDescriptors=2;
                check(device->CreateDescriptorHeap(&hdr_heap,
                    IID_PPV_ARGS(&hdr_exposure_rtv_heap)),"Create HDR exposure RTV heap");
                hdr_exposure_rtv_stride=device->GetDescriptorHandleIncrementSize(
                    D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
                hdr_heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
                hdr_heap.NumDescriptors=3;
                hdr_heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
                for(UINT i=0;i<2;++i) {
                    check(device->CreateDescriptorHeap(&hdr_heap,
                        IID_PPV_ARGS(&hdr_srvs[i])),"Create HDR tonemap SRV heap");
                    check(device->CreateDescriptorHeap(&hdr_heap,
                        IID_PPV_ARGS(&hdr_exposure_srvs[i])),"Create HDR metering SRV heap");
                }
                check(device->CreateDescriptorHeap(&hdr_heap,
                    IID_PPV_ARGS(&hdr_bloom_srvs)),"Create HDR bloom SRV heap");
            }
        }
        // The skydome root uses b0 for its camera, b1 for material tint,
        // and a shader-visible SRV table for the authored RGBA8 YTD texture.
        D3D12_ROOT_PARAMETER sky_params[3]{};
        sky_params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        sky_params[0].Descriptor.ShaderRegister=0;
        sky_params[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
        sky_params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        sky_params[1].Descriptor.ShaderRegister=1;
        sky_params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors=1;range.BaseShaderRegister=0;
        sky_params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        sky_params[2].DescriptorTable.NumDescriptorRanges=1;
        sky_params[2].DescriptorTable.pDescriptorRanges=&range;
        sky_params[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.MaxLOD=D3D12_FLOAT32_MAX;
        sampler.MaxAnisotropy=1;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC sky_root{};
        sky_root.NumParameters=3;sky_root.pParameters=sky_params;
        sky_root.NumStaticSamplers=1;sky_root.pStaticSamplers=&sampler;
        sky_root.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        binary.Reset();error.Reset();
        check(D3D12SerializeRootSignature(&sky_root,D3D_ROOT_SIGNATURE_VERSION_1,
            &binary,&error),"Serialize skydome root signature");
        check(device->CreateRootSignature(0,binary->GetBufferPointer(),binary->GetBufferSize(),
            IID_PPV_ARGS(&sky_signature)),"Create skydome root signature");
        auto sky_vs=compile_sky("sky_vertex_main","vs_5_0");
        auto sky_ps=compile_sky("sky_pixel_main","ps_5_0");
        D3D12_INPUT_ELEMENT_DESC sky_elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(SkyVertex,x),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(SkyVertex,u),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC sky_pso=pso;
        sky_pso.pRootSignature=sky_signature.Get();
        sky_pso.VS={sky_vs->GetBufferPointer(),sky_vs->GetBufferSize()};
        sky_pso.PS={sky_ps->GetBufferPointer(),sky_ps->GetBufferSize()};
        sky_pso.InputLayout={sky_elements,2};
        sky_pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        check(device->CreateGraphicsPipelineState(&sky_pso,IID_PPV_ARGS(&sky_pipeline)),
            "Create native D3D12 skydome pipeline");
        auto const sky_sdr_format=sky_pso.RTVFormats[0];
        if(hdr_enabled) {
            sky_pso.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
            check(device->CreateGraphicsPipelineState(&sky_pso,
                IID_PPV_ARGS(&hdr_sky_pipeline)),"Create HDR skydome pipeline");
        }
        // GPU atmosphere is a fullscreen background, not a geometry dome.
        // Keep a separate vertex shader and empty input layout: otherwise
        // some D3D12 drivers reject the mixed SV_VertexID/POSITION signature.
        auto sky_fullscreen_vs=compile_sky("sky_fullscreen_vertex_main","vs_5_0");
        sky_pso.VS={sky_fullscreen_vs->GetBufferPointer(),
                    sky_fullscreen_vs->GetBufferSize()};
        sky_pso.InputLayout={nullptr,0};
        sky_pso.RTVFormats[0]=sky_sdr_format;
        check(device->CreateGraphicsPipelineState(&sky_pso,
            IID_PPV_ARGS(&sky_fullscreen_pipeline)),
            "Create fullscreen D3D12 GPU Sky pipeline");
        if(hdr_enabled) {
            sky_pso.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
            check(device->CreateGraphicsPipelineState(&sky_pso,
                IID_PPV_ARGS(&hdr_sky_fullscreen_pipeline)),
                "Create HDR fullscreen D3D12 GPU Sky pipeline");
        }
        D3D12_DESCRIPTOR_HEAP_DESC srv_desc{};
        srv_desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srv_desc.NumDescriptors=1;srv_desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&srv_desc,IID_PPV_ARGS(&sky_srv_heap)),
            "Create skydome SRV heap");
        auto upload=heap(D3D12_HEAP_TYPE_UPLOAD);
        auto vertices=memory(UINT64(capacity)*sizeof(Vertex));
        check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,&vertices,
            D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&vertex_buffer)),
            "Create upload vertices");
        auto constants=memory(256);
        check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,&constants,
            D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&constant_buffer)),
            "Create camera constants");
        check(vertex_buffer->Map(0,nullptr,reinterpret_cast<void**>(&vertex_data)),
            "Map vertex upload");
        check(constant_buffer->Map(0,nullptr,reinterpret_cast<void**>(&camera_data)),
            "Map camera upload");
        auto make_constant=[&](ComPtr<ID3D12Resource>& buffer,unsigned char** bytes) {
            check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,&constants,
                D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&buffer)),
                "Create D3D12 render constants");
            check(buffer->Map(0,nullptr,reinterpret_cast<void**>(bytes)),
                "Map D3D12 render constants");
        };
        make_constant(sky_camera,&sky_camera_data);
        auto sky_constants=memory(12800); // SkyTint v4, 256-byte aligned
        check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,&sky_constants,
            D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&sky_tint)),
            "Create D3D12 sky constants");
        check(sky_tint->Map(0,nullptr,reinterpret_cast<void**>(&sky_tint_data)),
            "Map D3D12 sky constants");
        std::memset(sky_tint_data,0,12800);
        make_constant(hud_camera,&hud_camera_data);
        make_constant(grid_constant_buffer,&grid_constant_data);
        make_constant(grid_previous_buffer,&grid_previous_data);
        // Deferred CSM constants now occupy >256 bytes (3 light matrices).
        // Shadow VS uses a distinct 256-byte aligned CBV per cascade.
        auto make_large_constant=[&](ComPtr<ID3D12Resource>& buffer,
                                    unsigned char** bytes,UINT64 size) {
            auto desc=memory(size);
            check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,
                &desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
                IID_PPV_ARGS(&buffer)),"Create CSM constant buffer");
            check(buffer->Map(0,nullptr,reinterpret_cast<void**>(bytes)),
                "Map CSM constant buffer");
        };
        make_large_constant(deferred_constants,&deferred_constant_data,512);
        if(shadows_enabled)
            make_large_constant(sun_shadow_constants,&sun_shadow_constants_data,
                                cascade_count*256ull);
        if(postfx_enabled())make_constant(fxaa_constants,&fxaa_constant_data);
        using namespace northstarcpp::math;
        float4x4 identity{float4(1.f,0.f,0.f,0.f),float4(0.f,1.f,0.f,0.f),
                          float4(0.f,0.f,1.f,0.f),float4(0.f,0.f,0.f,1.f)};
        std::memcpy(hud_camera_data,&identity,sizeof(identity));
        vertex_view={vertex_buffer->GetGPUVirtualAddress(),capacity*sizeof(Vertex),sizeof(Vertex)};
        DXGI_SWAP_CHAIN_DESC1 chain{};
        chain.Format=DXGI_FORMAT_R8G8B8A8_UNORM;chain.SampleDesc.Count=1;
        chain.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;chain.BufferCount=buffer_count;
        chain.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain1> created;
        check(factory->CreateSwapChainForHwnd(queue.Get(),hwnd,&chain,nullptr,nullptr,
            &created),"Create D3D12 swapchain");
        check(created.As(&swapchain),"Query D3D12 swapchain");
        factory->MakeWindowAssociation(hwnd,DXGI_MWA_NO_ALT_ENTER);
        RECT rect{};GetClientRect(hwnd,&rect);
        if(rect.right>0&&rect.bottom>0)resize(rect.right,rect.bottom);
    }
} // namespace northstarcpp::render::d3d12::detail
