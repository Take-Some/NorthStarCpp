// D3D12 native character deformation: one compute sequence per frame,
// reusable world-space VB for shadow and opaque G-buffer draws.
#include "renderer_private.hpp"
#include "../shared/materials/character_deformation_source.hpp"
#include "../shared/materials/character_deformation_hlsl.hpp"
namespace northstarcpp::render::d3d12::detail {
namespace {
namespace deform=northstarcpp::render::deformation;
using namespace northstarcpp::shaders;
using R=ComPtr<ID3D12Resource>;
R allocation(ID3D12Device* d,UINT64 size,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES initial,bool uav=false){
    if(!size||size>UINT_MAX)throw std::invalid_argument("Resident buffer size");
    auto h=heap(type);auto desc=memory(size);if(uav)desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    R b;check(d->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&desc,initial,nullptr,IID_PPV_ARGS(&b)),"D3D12 resident buffer");return b;
}
void write(R const& b,void const* p,size_t n){
    void* mapped=nullptr;D3D12_RANGE read{0,0};
    check(b->Map(0,&read,&mapped),"Map resident upload");std::memcpy(mapped,p,n);
    D3D12_RANGE written{0,n};b->Unmap(0,&written);
}
void transition(ID3D12GraphicsCommandList* cmd,ID3D12Resource* res,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
    if(a==b)return;D3D12_RESOURCE_BARRIER br{};br.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    br.Transition={res,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};cmd->ResourceBarrier(1,&br);
}
void uav_barrier(ID3D12GraphicsCommandList* cmd){
    D3D12_RESOURCE_BARRIER br{};br.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;br.UAV.pResource=nullptr;cmd->ResourceBarrier(1,&br);
}
ComPtr<ID3DBlob> compile_compute(char const* source,char const* entry){
    ComPtr<ID3DBlob> b,err;auto hr=D3DCompile(source,std::strlen(source),"CharacterDeformation",nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&b,&err);
    if(FAILED(hr)&&err)throw std::runtime_error(std::string(entry)+": "+static_cast<char const*>(err->GetBufferPointer()));
    check(hr,entry);return b;
}
}
void RendererState::resident_init(){
    if(resident_signature)return;
    // Typed descriptors carry structured-buffer element counts and strides.
    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0]={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,11,0,0,0};
    ranges[1]={D3D12_DESCRIPTOR_RANGE_TYPE_UAV,4,0,0,0};
    D3D12_ROOT_PARAMETER p[5]{};
    for(UINT i=0;i<2;++i){p[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[i].DescriptorTable={1,&ranges[i]};p[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;}
    p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[2].Constants={0,0,8};
    p[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[3].Constants={5,0,16};
    p[4].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[4].Constants={6,0,8};
    D3D12_ROOT_SIGNATURE_DESC desc{};desc.NumParameters=5;desc.pParameters=p;
    ComPtr<ID3DBlob> signature,errors;auto hr=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,&errors);
    if(FAILED(hr)&&errors)throw std::runtime_error(static_cast<char const*>(errors->GetBufferPointer()));
    check(hr,"Serialize resident root");
    ComPtr<ID3D12RootSignature> root;check(device->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),IID_PPV_ARGS(&root)),"Create resident root");
    std::array<ComPtr<ID3D12PipelineState>,7> pipelines;
    const char* entries[]={"cs_skin","cs_anchor","cs_project_fused","cs_finalize_material","cs_project","cs_cloth_integrate","cs_cloth_solve"};
    for(unsigned i=0;i<(std::getenv("NORTHSTARCPP_EXPERIMENTAL_D3D12_XPBD")?7u:5u);++i){
        auto code=compile_compute(i?character_surface_corrective:character_deformation_compute,entries[i]);
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};ps.pRootSignature=root.Get();ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
        check(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pipelines[i])),entries[i]);
    }
    resident_pipelines=std::move(pipelines);resident_signature=std::move(root);
}
void RendererState::resident_begin(){
    ++resident_frame;resident_active.clear();
    // Existing renderer has one frame in flight. Wait only if this extension
    // has live allocations; no wait added for unrelated scenes.
    if(!resident_poses.empty())wait();
    for(auto i=resident_poses.begin();i!=resident_poses.end();)if(resident_frame-i->second.last>120)i=resident_poses.erase(i);else ++i;
    for(auto i=resident_meshes.begin();i!=resident_meshes.end();)if(resident_frame-i->second.last>120)i=resident_meshes.erase(i);else ++i;
}
bool RendererState::resident_has(uint64_t key)const{return resident_meshes.count(key)!=0;}
void RendererState::resident_register(NorthStarDeformMesh const& m){resident_register_impl(m,nullptr);}
void RendererState::resident_register_skin(NorthStarResidentSkinMesh const& skin){
    if(resident_has(skin.mesh_key))return;
    // Validate before constructing the borrowed view.
    auto validated=deform::prepare_skin(skin);
    std::vector<NorthStarDeformSection> sections;
    auto m=deform::skin_mesh_view(skin,sections);resident_register_impl(m,&skin);
}
void RendererState::resident_register_cloth(NorthStarGpuClothMesh const& c){
 auto const& m=c.topology;
 if(resident_has(m.mesh_key))return;
 auto range=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
 if(!c.mobility||!c.materials||!range(c.max_offset,.001f,.05f)||!range(c.compliance,0.f,.01f)||
    !range(c.gravity,0.f,30.f)||!range(c.damping,0.f,1.f)||!range(c.follow,0.f,1.f)||
    c.iterations<1||c.iterations>12||!m.triangle_count||!m.group_count||!m.edge_count)
    throw std::invalid_argument("Invalid GPU cloth settings");
 auto validated=deform::prepare(m);
 for(uint32_t i=0;i<m.edge_count;++i)if(m.edges[i].pad>1)throw std::invalid_argument("Unknown cloth constraint");
 std::vector<uint8_t> visited(m.vertex_count,0);
 for(uint32_t i=0;i<m.group_count;++i){
  if(!range(c.mobility[i],0.f,1.f))throw std::invalid_argument("Invalid cloth mobility");
  auto g=m.groups[i];
  for(uint32_t k=0;k<g.count;++k){
   auto v=m.members[g.start+k];
   if(visited[v]++||m.vertex_group[v]!=i)throw std::invalid_argument("Invalid cloth transfer mapping");
  }
 }
 for(uint32_t i=0;i<m.vertex_count;++i)if((m.vertex_group[i]!=UINT32_MAX)!=bool(visited[i]))throw std::invalid_argument("Incomplete cloth transfer mapping");
 NorthStarResidentSkinMesh skin{m.mesh_key,m.vertices,m.vertex_count,m.joint_count,m.indices,m.index_count,c.materials,m.section_count};
 auto validated_skin=deform::prepare_skin(skin);
 for(uint32_t i=0;i<m.section_count;++i)
  if(c.materials[i].first_index!=m.sections[i].first_index||c.materials[i].index_count!=m.sections[i].index_count)
   throw std::invalid_argument("Cloth section mapping");
 resident_register_impl(m,&skin,&c);
}
void RendererState::resident_register_impl(NorthStarDeformMesh const& m,NorthStarResidentSkinMesh const* skin,NorthStarGpuClothMesh const* cloth){
    if(resident_has(m.mesh_key))return;
    auto prepared=skin&&!cloth?deform::prepare_skin(*skin):deform::prepare(m);resident_init();
    wait();ensure_material_buffers(0,0);
    ResidentMesh dst{};dst.vertices=m.vertex_count;dst.joints=m.joint_count;dst.groups=m.group_count;dst.colors=m.color_count;dst.last=resident_frame;
    if(cloth){
        dst.cloth_triangles=m.triangle_count;dst.cloth_members=m.member_count;dst.cloth_edges=m.edge_count;dst.cloth_iterations=cloth->iterations;
        dst.cloth_offset=cloth->max_offset;dst.cloth_compliance=cloth->compliance;dst.cloth_gravity=cloth->gravity;
        dst.cloth_damping=cloth->damping;dst.cloth_follow=cloth->follow;
    }
    ComPtr<ID3D12CommandAllocator> a;ComPtr<ID3D12GraphicsCommandList> cmd;
    check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&a)),"Resident upload allocator");
    check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,a.Get(),nullptr,IID_PPV_ARGS(&cmd)),"Resident upload list");
    std::vector<R> staging;
    auto source=[&](void const* data,UINT64 bytes,D3D12_RESOURCE_STATES state=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE){
        auto upload=allocation(device.Get(),bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        write(upload,data,size_t(bytes));
        auto gpu=allocation(device.Get(),bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyBufferRegion(gpu.Get(),0,upload.Get(),0,bytes);transition(cmd.Get(),gpu.Get(),D3D12_RESOURCE_STATE_COPY_DEST,state);
        staging.push_back(std::move(upload));return gpu;
    };
    dst.input=source(prepared.input.data(),UINT64(m.vertex_count)*96);dst.uv=source(prepared.uv.data(),UINT64(m.vertex_count)*8);
    dst.indices=source(m.indices,UINT64(m.index_count)*4,D3D12_RESOURCE_STATE_INDEX_BUFFER);
    dst.index_view={dst.indices->GetGPUVirtualAddress(),m.index_count*4,DXGI_FORMAT_R32_UINT};
    if(!skin||cloth){
    dst.topology[0]=source(m.groups,UINT64(m.group_count)*8);
    if(cloth){
        std::vector<uint32_t> packed(m.members,m.members+m.member_count);packed.resize(size_t(m.member_count)+m.group_count);
        std::memcpy(packed.data()+m.member_count,cloth->mobility,size_t(m.group_count)*4);
        dst.topology[1]=source(packed.data(),UINT64(packed.size())*4);
    }else dst.topology[1]=source(m.members,UINT64(m.member_count)*4);
    dst.topology[2]=source(m.edges,UINT64(m.edge_count)*16);dst.topology[3]=source(m.vertex_group,UINT64(m.vertex_count)*4);
    dst.topology[4]=source(m.adjacency,UINT64(m.vertex_count)*8);dst.topology[5]=source(m.faces,UINT64(m.face_count)*4);
    dst.topology[6]=source(m.triangles,UINT64(m.triangle_count)*16);dst.color=source(m.colors,UINT64(m.color_count)*8);
    dst.topology_counts={m.group_count,m.member_count+(cloth?m.group_count:0),m.edge_count,m.vertex_count,m.vertex_count,m.face_count,m.triangle_count};
    dst.color_ranges.assign(m.colors,m.colors+m.color_count);
    }

    std::vector<MaterialTextureUpload> pending;UploadPages::Batch uploads(upload_pages,device.Get(),fence->GetCompletedValue());
    dst.constants=allocation(device.Get(),UINT64(m.section_count)*256,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    std::vector<unsigned char> constants(size_t(m.section_count)*256);
    D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.NumDescriptors=m.section_count*5;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    check(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&dst.srvs)),"Resident material heap");
    auto handle=dst.srvs->GetCPUDescriptorHandleForHeapStart();auto step=device->GetDescriptorHandleIncrementSize(hd.Type);
    for(uint32_t i=0;i<m.section_count;++i){
        auto const& sec=m.sections[i];auto const& src=sec.material;MaterialDraw d{};d.first=sec.first_index;d.count=sec.index_count;
        if(skin){
            auto const& policy=skin->sections[i].material;d.blend_mode=policy.blend_mode;
            if(d.blend_mode==1||d.blend_mode==2){
                d.variant_prefix=northstarcpp::shaders::material_shader_prefix(nullptr,0,d.blend_mode,policy.alpha_cutoff);
                d.variant_pipeline=create_material_graph_pso(device,material_signature,d.variant_prefix,d.blend_mode,hdr_enabled,gbuffer_v2);
            }
        }
        std::copy_n(src.base_color,4,d.params.base_color);d.params.factors[0]=src.roughness;d.params.factors[1]=src.metallic;d.params.factors[2]=src.unlit?1.f:0.f;d.params.factors[3]=float(northstar_material_shading_model(src.reserved));
        for(unsigned k=0;k<5;++k){
            auto const& tex=src.textures[k];if(tex.rgba8||tex.width||tex.height||tex.data_bytes){d.maps[k]=material_texture(tex,k==0||k==4,pending,uploads);d.params.present[0]|=1u<<k;}
            D3D12_SHADER_RESOURCE_VIEW_DESC sd{};sd.Format=d.maps[k]?d.maps[k]->format:DXGI_FORMAT_R8G8B8A8_UNORM;sd.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;sd.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;sd.Texture2D.MipLevels=1;
            device->CreateShaderResourceView(d.maps[k]?d.maps[k]->texture.Get():nullptr,&sd,handle);handle.ptr+=step;
        }
        std::memcpy(constants.data()+size_t(i)*256,&d.params,sizeof(d.params));dst.materials.push_back(std::move(d));
    }
    write(dst.constants,constants.data(),constants.size());
    for(auto const& image:pending){
        D3D12_TEXTURE_COPY_LOCATION dest{};dest.pResource=image.texture->texture.Get();dest.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION src{};src.pResource=image.staging.resource;src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint.Offset=image.staging.offset;
        src.PlacedFootprint.Footprint={image.texture->format,image.width,image.height,1,image.pitch};
        cmd->CopyTextureRegion(&dest,0,0,0,&src,nullptr);transition(cmd.Get(),dest.pResource,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    check(cmd->Close(),"Close resident upload");ID3D12CommandList* work[]={cmd.Get()};queue->ExecuteCommandLists(1,work);
    auto ticket=++fence_value;uploads.retire(ticket);check(queue->Signal(fence.Get(),ticket),"Resident upload fence");wait_for_fence(ticket);
    for(auto const& image:pending){material_texture_cache.emplace(image.fingerprint,image.texture);material_cache_bytes+=image.texture->source.size();}
    resident_meshes.emplace(m.mesh_key,std::move(dst));++resident_stats.mesh_uploads;resident_stats.source_upload_bytes+=cloth?deform::source_bytes(m)+uint64_t(m.group_count)*4:skin?uint64_t(m.vertex_count)*104+uint64_t(m.index_count)*4:deform::source_bytes(m);
}
void RendererState::resident_submit(NorthStarDeformPose const& p){
    auto it=resident_meshes.find(p.mesh_key);if(it==resident_meshes.end())throw std::invalid_argument("Unknown resident mesh");
    auto& m=it->second;deform::validate_pose(p,m.joints);
    auto& q=resident_poses[p.entity_id];
    if(q.mesh_key!=p.mesh_key){
        ResidentPose n{};n.mesh_key=p.mesh_key;n.last=UINT64_MAX;
        n.palette=allocation(device.Get(),UINT64(m.joints)*64+(m.cloth_triangles?NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES*32:0),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        auto gpu=[&](UINT64 bytes,D3D12_RESOURCE_STATES state){return allocation(device.Get(),bytes,D3D12_HEAP_TYPE_DEFAULT,state,true);};
        n.skin=gpu(UINT64(m.vertices)*32,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if(m.groups)n.anchors=gpu(UINT64(m.groups)*16,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const UINT64 point_count=UINT64(m.groups)*(m.cloth_triangles?3:1)+m.cloth_edges;
        if(m.groups)n.points=gpu(point_count*16,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        n.output=gpu(UINT64(m.vertices)*32,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        if(std::getenv("NORTHSTARCPP_ENABLE_CHARACTER_HISTORY"))
            n.previous=gpu(UINT64(m.vertices)*32,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);

        n.view={n.output->GetGPUVirtualAddress(),m.vertices*32,32};
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;hd.NumDescriptors=30;
        check(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&n.compute_heap)),"Resident compute heap");
        auto start=n.compute_heap->GetCPUDescriptorHandleForHeapStart();auto stride=device->GetDescriptorHandleIncrementSize(hd.Type);
        auto at=[&](unsigned i){return D3D12_CPU_DESCRIPTOR_HANDLE{start.ptr+SIZE_T(i)*stride};};
        auto sr=[&](unsigned i,ID3D12Resource* r,UINT count,UINT element){
            D3D12_SHADER_RESOURCE_VIEW_DESC sd{};sd.Format=DXGI_FORMAT_UNKNOWN;sd.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            sd.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;sd.Buffer.NumElements=count;sd.Buffer.StructureByteStride=element;
            device->CreateShaderResourceView(r,&sd,at(i));
        };
        auto uw=[&](unsigned i,ID3D12Resource* r,UINT count,UINT element){
            D3D12_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;ud.Buffer.StructureByteStride=element;
            device->CreateUnorderedAccessView(r,nullptr,&ud,at(i));
        };
        for(unsigned base:{0u,15u}){for(unsigned i=0;i<11;++i)sr(base+i,nullptr,1,16);for(unsigned i=0;i<4;++i)uw(base+11+i,nullptr,1,16);}
        sr(0,m.input.Get(),m.vertices,96);sr(1,n.palette.Get(),m.joints,64);uw(11,n.skin.Get(),m.vertices,32);
        sr(15,n.skin.Get(),m.vertices,32);constexpr UINT widths[]={8,4,16,4,8,4,16};
        if(m.groups)for(unsigned i=0;i<7;++i)sr(16+i,m.topology[i].Get(),m.topology_counts[i],widths[i]);
        if(m.cloth_triangles){
            D3D12_SHADER_RESOURCE_VIEW_DESC sd{};sd.Format=DXGI_FORMAT_UNKNOWN;sd.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            sd.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;sd.Buffer.FirstElement=UINT64(m.joints)*2;
            sd.Buffer.NumElements=NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES;sd.Buffer.StructureByteStride=32;
            device->CreateShaderResourceView(n.palette.Get(),&sd,at(23));
        }
        sr(24,m.uv.Get(),m.vertices,8);if(m.groups)sr(25,m.color.Get(),m.colors,8);
        if(m.groups){uw(26,n.anchors.Get(),m.groups,16);uw(27,n.points.Get(),UINT(point_count),16);}uw(29,n.output.Get(),m.vertices,32);
        q=std::move(n);
    }
    if(q.last==resident_frame)throw std::invalid_argument("Duplicate resident entity");
    // begin_frame waited for the previous GPU use. Rotate resources, not bytes.
    q.previous_valid=q.previous && q.rendered!=UINT64_MAX && q.rendered+1==resident_frame;
    if(q.previous_valid){
        std::swap(q.output,q.previous);
        q.view.BufferLocation=q.output->GetGPUVirtualAddress();
        auto handle=q.compute_heap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr+=SIZE_T(29)*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;
        ud.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=m.vertices;ud.Buffer.StructureByteStride=32;
        device->CreateUnorderedAccessView(q.output.Get(),nullptr,&ud,handle);
    }

    q.cloth_reset=true;q.cloth_dt=0;q.cloth_capsules=0;
    q.last=m.last=resident_frame;std::copy_n(p.world,16,q.world.data());write(q.palette,p.palette,size_t(m.joints)*64);
    resident_stats.palette_upload_bytes+=uint64_t(m.joints)*64;resident_active.push_back(p.entity_id);
}
void RendererState::resident_submit_cloth(NorthStarGpuClothPose const& p){
 auto const& m=resident_meshes.at(p.skin.mesh_key);
 if(!m.cloth_triangles||!std::isfinite(p.dt)||p.dt<0)throw std::invalid_argument("Invalid cloth pose");
 auto it=resident_poses.find(p.skin.entity_id);
 bool reset=p.reset||p.dt<=0||p.dt>1.f/15.f||it==resident_poses.end();
 if(!reset){
  auto const& q=it->second;
  reset=q.mesh_key!=p.skin.mesh_key||q.rendered==UINT64_MAX||q.rendered+1!=resident_frame;
  float dx=q.world[12]-p.skin.world[12],dy=q.world[13]-p.skin.world[13],dz=q.world[14]-p.skin.world[14];
  reset=reset||dx*dx+dy*dy+dz*dz>1.f;
 }
 resident_submit(p.skin);auto& q=resident_poses.at(p.skin.entity_id);
 q.cloth_reset=reset;q.cloth_dt=std::clamp(p.dt,1.f/240.f,1.f/15.f);
}
void RendererState::resident_submit_cloth_contact(NorthStarGpuClothContactPose const& p){
    if(p.capsule_count>NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES||(p.capsule_count&&!p.capsules))
        throw std::invalid_argument("Invalid GPU cloth capsule count");
    static_assert(sizeof(NorthStarGpuClothCapsule)==32);
    for(uint32_t i=0;i<p.capsule_count;++i){
        auto const& c=p.capsules[i];
        for(float v:c.start)if(!std::isfinite(v)||std::abs(v)>10000.f)throw std::invalid_argument("Invalid capsule start");
        for(float v:c.end)if(!std::isfinite(v)||std::abs(v)>10000.f)throw std::invalid_argument("Invalid capsule end");
        if(!std::isfinite(c.radius)||c.radius<=0||c.radius>1.f||!std::isfinite(c.margin)||c.margin<0||c.margin>.04f)
            throw std::invalid_argument("Invalid capsule radius/margin");
    }
    resident_submit_cloth(p.cloth);auto& q=resident_poses.at(p.cloth.skin.entity_id);
    if(p.capsule_count){
        void* ptr=nullptr;D3D12_RANGE read{0,0};
        check(q.palette->Map(0,&read,&ptr),"Map D3D12 cloth capsule upload");
        SIZE_T offset=SIZE_T(p.cloth.skin.joint_count)*64,bytes=SIZE_T(p.capsule_count)*32;
        std::memcpy(static_cast<char*>(ptr)+offset,p.capsules,bytes);
        D3D12_RANGE written{offset,offset+bytes};q.palette->Unmap(0,&written);
    }
    q.cloth_capsules=p.capsule_count;
}
void RendererState::record_resident_compute(){
    auto* cmd=commands.Get();if(resident_active.empty())return;
    cmd->SetComputeRootSignature(resident_signature.Get());
    const bool staged=std::any_of(resident_active.begin(),resident_active.end(),[&](auto id){
        return resident_meshes.at(resident_poses.at(id).mesh_key).cloth_triangles!=0;
    });
    if(staged){
        struct ClothPush {float dt,compliance,gravity,damping,follow;uint32_t reset,members,triangles;};
        for(unsigned stage=0;stage<4;++stage){
            for(auto id:resident_active){
                auto& q=resident_poses.at(id);auto& m=resident_meshes.at(q.mesh_key);
                if((stage==1||stage==2)&&!m.groups)continue;
                if(stage==0&&q.skin_read)transition(cmd,q.skin.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                ID3D12DescriptorHeap* heaps[]={q.compute_heap.Get()};cmd->SetDescriptorHeaps(1,heaps);
                auto h=q.compute_heap->GetGPUDescriptorHandleForHeapStart();auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                unsigned base=stage==0?0:15;
                cmd->SetComputeRootDescriptorTable(0,{h.ptr+UINT64(base)*stride});
                cmd->SetComputeRootDescriptorTable(1,{h.ptr+UINT64(base+11)*stride});
                auto dispatch=[&](unsigned pipe,UINT n){cmd->SetPipelineState(resident_pipelines[pipe].Get());cmd->Dispatch(n,1,1);++resident_stats.compute_dispatches;};
                if(stage==0){
                    uint32_t skin[8]={m.vertices,m.joints,0,0,0,0,0,0};
                    cmd->SetComputeRoot32BitConstants(2,8,skin,0);dispatch(0,(m.vertices+63)/64);
                }else{
                    deform::Settings s{0,m.groups,m.vertices,m.groups,m.cloth_triangles?m.cloth_offset:.025f,1.5f,{m.cloth_triangles?1u:0u,0}};
                    if(m.cloth_triangles){
                        ClothPush c{q.cloth_dt,m.cloth_compliance,m.cloth_gravity,m.cloth_damping,m.cloth_follow,(q.cloth_reset?1u:0u)|(q.cloth_capsules<<1u)|(std::getenv("NORTHSTARCPP_EXPERIMENTAL_D3D12_CLOTH_SELF_CONTACT")?64u:0u),m.cloth_members,m.cloth_triangles};
                        cmd->SetComputeRoot32BitConstants(4,8,&c,0);
                    }
                    if(stage==1){cmd->SetComputeRoot32BitConstants(2,8,&s,0);dispatch(m.cloth_triangles?5:1,(m.groups+63)/64);}
                    else if(stage==2){
                        s.start=m.cloth_triangles?m.cloth_iterations:24;s.count=m.colors;
                        cmd->SetComputeRoot32BitConstants(2,8,&s,0);dispatch(m.cloth_triangles?6:2,1);
                    }else{
                        s.count=m.vertices;cmd->SetComputeRoot32BitConstants(2,8,&s,0);
                        cmd->SetComputeRoot32BitConstants(3,16,q.world.data(),0);dispatch(3,(m.vertices+63)/64);
                    }
                }
            }
            if(stage==0){
                for(auto id:resident_active){auto& q=resident_poses.at(id);transition(cmd,q.skin.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);q.skin_read=true;}
            }else if(stage<3)uav_barrier(cmd);
        }
        return;
    }
    for(auto id:resident_active){
        auto& q=resident_poses.at(id);auto& m=resident_meshes.at(q.mesh_key);
        if(q.skin_read)transition(cmd,q.skin.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        // Output UAV transition is lowered by Render Graph before this pass.
        ID3D12DescriptorHeap* heaps[]={q.compute_heap.Get()};cmd->SetDescriptorHeaps(1,heaps);
        auto heap_start=q.compute_heap->GetGPUDescriptorHandleForHeapStart();
        auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto table=[&](unsigned base){cmd->SetComputeRootDescriptorTable(0,{heap_start.ptr+UINT64(base)*stride});cmd->SetComputeRootDescriptorTable(1,{heap_start.ptr+UINT64(base+11)*stride});};
        auto dispatch=[&](unsigned p,UINT groups){cmd->SetPipelineState(resident_pipelines[p].Get());cmd->Dispatch(groups,1,1);++resident_stats.compute_dispatches;};
        uint32_t skin[8]={m.vertices,m.joints,0,0,0,0,0,0};cmd->SetComputeRoot32BitConstants(2,8,skin,0);
        table(0);dispatch(0,(m.vertices+63)/64);
        transition(cmd,q.skin.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);q.skin_read=true;
        table(15);deform::Settings s{0,m.groups,m.vertices,m.groups,.025f,1.5f,{0,0}};
        if(m.groups){
        cmd->SetComputeRoot32BitConstants(2,8,&s,0);dispatch(1,(m.groups+63)/64);uav_barrier(cmd);
        if(std::getenv("NORTHSTARCPP_D3D12_DEFORM_FUSED")){
            s.start=24;s.count=m.colors;cmd->SetComputeRoot32BitConstants(2,8,&s,0);dispatch(2,1);uav_barrier(cmd);
        }else for(unsigned i=0;i<24;++i)for(unsigned k=0;k<m.colors;++k){
            auto c=m.color_ranges[i%2?m.colors-1-k:k];s.start=c.start;s.count=c.count;
            cmd->SetComputeRoot32BitConstants(2,8,&s,0);dispatch(4,(c.count+63)/64);uav_barrier(cmd);
        }
        }
        s.start=0;s.count=m.vertices;cmd->SetComputeRoot32BitConstants(2,8,&s,0);cmd->SetComputeRoot32BitConstants(3,16,q.world.data(),0);
        dispatch(3,(m.vertices+63)/64);
    }
}
void RendererState::record_resident_shadow(UINT cascade){
    if(resident_active.empty())return;
    commands->SetGraphicsRootSignature(signature.Get());commands->SetGraphicsRootConstantBufferView(0,sun_shadow_constants->GetGPUVirtualAddress()+UINT64(cascade)*256);
    commands->SetPipelineState(shadow_material_pso.Get());commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    for(auto id:resident_active){auto const& q=resident_poses.at(id);auto const& m=resident_meshes.at(q.mesh_key);commands->IASetVertexBuffers(0,1,&q.view);commands->IASetIndexBuffer(&m.index_view);for(auto const& d:m.materials){if(d.blend_mode>=1)continue;commands->DrawIndexedInstanced(d.count,1,d.first,0,0);++resident_stats.indexed_draws;}}
}
void RendererState::record_resident_opaque(){
    if(resident_active.empty())return;
    commands->SetGraphicsRootSignature(material_signature.Get());commands->SetGraphicsRootConstantBufferView(0,material_camera_gpu->GetGPUVirtualAddress());
    commands->SetPipelineState(material_pipeline.Get());commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto step=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for(auto id:resident_active){
        auto const& q=resident_poses.at(id);auto const& m=resident_meshes.at(q.mesh_key);
        ID3D12DescriptorHeap* heaps[]={m.srvs.Get()};commands->SetDescriptorHeaps(1,heaps);commands->IASetVertexBuffers(0,1,&q.view);commands->IASetIndexBuffer(&m.index_view);
        auto h=m.srvs->GetGPUDescriptorHandleForHeapStart();
        for(UINT i=0;i<m.materials.size();++i){
            auto const& d=m.materials[i];if(d.blend_mode>=2){h.ptr+=UINT64(step)*5;continue;}commands->SetPipelineState(d.variant_pipeline?d.variant_pipeline.Get():material_pipeline.Get());commands->SetGraphicsRootConstantBufferView(1,m.constants->GetGPUVirtualAddress()+UINT64(i)*256);
            commands->SetGraphicsRootDescriptorTable(2,h);commands->DrawIndexedInstanced(d.count,1,d.first,0,0);++resident_stats.indexed_draws;h.ptr+=UINT64(step)*5;
        }
    }
}
void RendererState::record_resident_wetness(const northstarcpp::math::float3& eye){
    std::vector<uint64_t> visible;
    for(auto id:resident_active){
        auto const& m=resident_meshes.at(resident_poses.at(id).mesh_key);
        if(std::any_of(m.materials.begin(),m.materials.end(),[](auto const& d){return d.blend_mode==2;}))visible.push_back(id);
    }
    if(visible.empty())return;
    auto dist=[&](uint64_t id){auto const& w=resident_poses.at(id).world;
        float x=w[12]-eye.x,y=w[13]-eye.y,z=w[14]-eye.z;return x*x+y*y+z*z;};
    std::stable_sort(visible.begin(),visible.end(),[&](auto a,auto b){return dist(a)>dist(b);});
    commands->SetGraphicsRootSignature(material_signature.Get());
    commands->SetGraphicsRootConstantBufferView(0,material_camera_gpu->GetGPUVirtualAddress());
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto step=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for(auto id:visible){
        auto const& q=resident_poses.at(id);auto const& m=resident_meshes.at(q.mesh_key);
        ID3D12DescriptorHeap* heaps[]{m.srvs.Get()};commands->SetDescriptorHeaps(1,heaps);
        commands->IASetVertexBuffers(0,1,&q.view);commands->IASetIndexBuffer(&m.index_view);
        for(UINT i=0;i<m.materials.size();++i){
            auto const& d=m.materials[i];if(d.blend_mode!=2)continue;
            auto h=m.srvs->GetGPUDescriptorHandleForHeapStart();h.ptr+=UINT64(step)*5*i;
            commands->SetPipelineState(d.variant_pipeline.Get());
            commands->SetGraphicsRootConstantBufferView(1,m.constants->GetGPUVirtualAddress()+UINT64(i)*256);
            commands->SetGraphicsRootDescriptorTable(2,h);
            commands->DrawIndexedInstanced(d.count,1,d.first,0,0);++resident_stats.indexed_draws;
        }
    }
}
void RendererState::resident_readback(uint64_t entity,NorthStarMaterialVertex* out,uint32_t count,bool previous){
    auto& q=resident_poses.at(entity);
    auto const& m=resident_meshes.at(q.mesh_key);
    if(q.rendered!=resident_frame||count!=m.vertices||(previous&&!q.previous_valid))
        throw std::invalid_argument("No current resident output or incorrect vertex count");
    wait();
    auto* source=previous?q.previous.Get():q.output.Get();
    auto const bytes=UINT64(count)*sizeof(NorthStarMaterialVertex);
    auto readback=allocation(device.Get(),bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
    ComPtr<ID3D12CommandAllocator> a;ComPtr<ID3D12GraphicsCommandList> cmd;
    check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&a)),"QA readback allocator");
    check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,a.Get(),nullptr,IID_PPV_ARGS(&cmd)),"QA readback commands");
    transition(cmd.Get(),source,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->CopyBufferRegion(readback.Get(),0,source,0,bytes);
    transition(cmd.Get(),source,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
    check(cmd->Close(),"QA readback close");ID3D12CommandList* work[]{cmd.Get()};queue->ExecuteCommandLists(1,work);
    auto ticket=++fence_value;check(queue->Signal(fence.Get(),ticket),"QA readback signal");wait_for_fence(ticket);
    void* data=nullptr;D3D12_RANGE range{0,SIZE_T(bytes)};check(readback->Map(0,&range,&data),"QA readback map");
    std::memcpy(out,data,size_t(bytes));D3D12_RANGE written{0,0};readback->Unmap(0,&written);
}

}
