// D3D11 native resident character implementation. RendererState owns resources.
#include "renderer_private.hpp"
#include "../shared/materials/character_deformation_hlsl.hpp"
namespace northstarcpp::render::d3d11::detail {
namespace {
using namespace northstarcpp::shaders;
struct Input {float p[4],n[4];uint32_t j[8];float w[8];};
struct Settings {uint32_t start,count,vertices,groups;float offset,stretch;uint32_t pad[2];};
static_assert(sizeof(Input)==96&&sizeof(Settings)==32);
using B=Microsoft::WRL::ComPtr<ID3D11Buffer>;
using S=Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>;
using U=Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>;
B buffer(ID3D11Device* dev,UINT n,UINT stride,UINT bind,void const* data=nullptr,bool structured=true){
    if(!n||!stride||uint64_t(n)*stride>UINT32_MAX)throw std::invalid_argument("Invalid resident allocation");
    D3D11_BUFFER_DESC d{};d.ByteWidth=n*stride;d.BindFlags=bind;
    d.Usage=data?D3D11_USAGE_IMMUTABLE:D3D11_USAGE_DEFAULT;
    if(structured){d.StructureByteStride=stride;d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;}
    D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data;B b;
    check(dev->CreateBuffer(&d,data?&init:nullptr,&b),"Resident character buffer");return b;
}
S srv(ID3D11Device* dev,ID3D11Buffer* b,UINT n){
    D3D11_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_UNKNOWN;d.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;d.Buffer.NumElements=n;
    S v;check(dev->CreateShaderResourceView(b,&d,&v),"Resident character SRV");return v;
}
U uav(ID3D11Device* dev,ID3D11Buffer* b,UINT n){
    D3D11_UNORDERED_ACCESS_VIEW_DESC d{};d.Format=DXGI_FORMAT_UNKNOWN;d.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;d.Buffer.NumElements=n;
    U v;check(dev->CreateUnorderedAccessView(b,&d,&v),"Resident character UAV");return v;
}
template<class T>S immutable(ID3D11Device* d,T const* p,uint32_t n){
    if(!p||!n)throw std::invalid_argument("Empty resident topology");
    auto b=buffer(d,n,sizeof(T),D3D11_BIND_SHADER_RESOURCE,p);return srv(d,b.Get(),n);
}
void range(NorthStarDeformRange r,uint32_t size){if(r.start>size||r.count>size-r.start)throw std::invalid_argument("Invalid resident range");}
Microsoft::WRL::ComPtr<ID3DBlob> shader(char const* src,char const* entry,char const* profile){
    Microsoft::WRL::ComPtr<ID3DBlob> b,err;
    auto result=D3DCompile(src,std::strlen(src),"NorthStar.Character",nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,&b,&err);
    if(FAILED(result)&&err)throw std::runtime_error(std::string(entry)+": "+static_cast<char const*>(err->GetBufferPointer()));
    check(result,entry);return b;
}
}
void RendererState::resident_init(){
    if(resident_vs)return;
    auto cs=[&](char const* source,char const* entry){auto b=shader(source,entry,"cs_5_0");Microsoft::WRL::ComPtr<ID3D11ComputeShader> s;check(device->CreateComputeShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&s),entry);return s;};
    auto skin=cs(character_deformation_compute,"cs_skin"),anchor=cs(character_surface_corrective,"cs_anchor"),project=cs(character_surface_corrective,"cs_project"),finish=cs(character_surface_corrective,"cs_finalize");
    auto fused=cs(character_surface_corrective,"cs_project_fused");
    auto code=shader(character_surface_corrective,"vs_character_material","vs_5_0");
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs;check(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs),"Resident character VS");
    auto settings=buffer(device.get(),1,sizeof(Settings),D3D11_BIND_CONSTANT_BUFFER,nullptr,false);
    auto world=buffer(device.get(),1,64,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);
    resident_skin=std::move(skin);resident_anchor=std::move(anchor);resident_project=std::move(project);resident_fused=std::move(fused);resident_finish=std::move(finish);
    resident_settings=std::move(settings);resident_world=std::move(world);resident_vs=std::move(vs);
}
void RendererState::resident_begin(){
    ++resident_frame;resident_active.clear();
    for(auto i=resident_poses.begin();i!=resident_poses.end();)if(resident_frame-i->second->last>120)i=resident_poses.erase(i);else ++i;
    for(auto i=resident_meshes.begin();i!=resident_meshes.end();)if(resident_frame-i->second->last>120)i=resident_meshes.erase(i);else ++i;
}
bool RendererState::resident_has(uint64_t key)const{return resident_meshes.count(key)!=0;}
void RendererState::resident_register(NorthStarDeformMesh const& m){
    if(resident_has(m.mesh_key))return;
    if(!m.mesh_key||!m.vertices||!m.indices||!m.sections||!m.groups||!m.members||!m.edges||!m.colors||!m.vertex_group||!m.adjacency||!m.faces||!m.triangles||
       !m.vertex_count||!m.joint_count||m.joint_count>4096||!m.index_count||m.index_count%3||!m.section_count||!m.group_count||!m.color_count||!m.edge_count)
        throw std::invalid_argument("Invalid resident mesh");
    resident_init();
    auto dst=std::make_unique<ResidentMesh>();dst->vertices=m.vertex_count;dst->joints=m.joint_count;dst->groups=m.group_count;dst->last=resident_frame;
    std::vector<Input> input(m.vertex_count);std::vector<std::array<float,2>> uv(m.vertex_count);
    for(uint32_t i=0;i<m.vertex_count;++i){
        auto const& v=m.vertices[i];auto& q=input[i];q={};q.p[0]=v.x;q.p[1]=v.y;q.p[2]=v.z;q.p[3]=1;q.n[0]=v.nx;q.n[1]=v.ny;q.n[2]=v.nz;uv[i]={v.u,v.v};
        for(float f:{v.x,v.y,v.z,v.nx,v.ny,v.nz,v.u,v.v})if(!std::isfinite(f))throw std::invalid_argument("Nonfinite resident vertex");
        float sum=0;for(unsigned k=0;k<8;++k){q.j[k]=v.joints[k];q.w[k]=v.weights[k];if(!std::isfinite(q.w[k])||q.w[k]<0||(q.w[k]>0&&q.j[k]>=m.joint_count))throw std::invalid_argument("Resident weights");sum+=q.w[k];}
        if(std::abs(sum-1.f)>.01f)throw std::invalid_argument("Resident weight total");
        auto g=m.vertex_group[i];if(g!=UINT32_MAX&&g>=m.group_count)throw std::invalid_argument("Resident vertex group");
        range(m.adjacency[i],m.face_count);
    }
    for(uint32_t i=0;i<m.index_count;++i)if(m.indices[i]>=m.vertex_count)throw std::invalid_argument("Resident index");
    for(uint32_t i=0;i<m.group_count;++i){range(m.groups[i],m.member_count);if(!m.groups[i].count)throw std::invalid_argument("Empty group");}
    for(uint32_t i=0;i<m.member_count;++i)if(m.members[i]>=m.vertex_count)throw std::invalid_argument("Resident member");
    for(uint32_t i=0;i<m.face_count;++i)if(m.faces[i]>=m.triangle_count)throw std::invalid_argument("Resident face");
    for(uint32_t i=0;i<m.triangle_count;++i){auto t=m.triangles[i];if(t.a>=m.vertex_count||t.b>=m.vertex_count||t.c>=m.vertex_count)throw std::invalid_argument("Resident triangle");}
    uint32_t cursor=0;
    for(uint32_t i=0;i<m.color_count;++i){
        auto c=m.colors[i];range(c,m.edge_count);if(c.start!=cursor||!c.count)throw std::invalid_argument("Resident color partition");cursor+=c.count;
        std::unordered_set<uint32_t> used;
        for(uint32_t k=c.start;k<cursor;++k){auto e=m.edges[k];if(e.a>=m.group_count||e.b>=m.group_count||!std::isfinite(e.rest)||e.rest<=0||!used.insert(e.a).second||!used.insert(e.b).second)throw std::invalid_argument("Conflicting resident edges");}
    }
    if(cursor!=m.edge_count)throw std::invalid_argument("Incomplete resident color partition");
    dst->colors.assign(m.colors,m.colors+m.color_count);
    dst->color_srv=immutable(device.get(),m.colors,m.color_count);
    dst->input=immutable(device.get(),input.data(),m.vertex_count);dst->uv=immutable(device.get(),uv.data(),m.vertex_count);
    dst->indices=buffer(device.get(),m.index_count,4,D3D11_BIND_INDEX_BUFFER,m.indices,false);
    dst->topology[0]=immutable(device.get(),m.groups,m.group_count);dst->topology[1]=immutable(device.get(),m.members,m.member_count);
    dst->topology[2]=immutable(device.get(),m.edges,m.edge_count);dst->topology[3]=immutable(device.get(),m.vertex_group,m.vertex_count);
    dst->topology[4]=immutable(device.get(),m.adjacency,m.vertex_count);dst->topology[5]=immutable(device.get(),m.faces,m.face_count);
    dst->topology[6]=immutable(device.get(),m.triangles,m.triangle_count);
    for(uint32_t i=0;i<m.section_count;++i){
        auto const& sec=m.sections[i];range({sec.first_index,sec.index_count},m.index_count);
        if(!sec.index_count||sec.index_count%3)throw std::invalid_argument("Resident section");
        MaterialDraw d;d.first=sec.first_index;d.count=sec.index_count;auto const& src=sec.material;
        std::copy_n(src.base_color,4,d.params.base_color);d.params.factors[0]=src.roughness;d.params.factors[1]=src.metallic;d.params.factors[2]=src.unlit?1.f:0.f;d.params.factors[3]=float(northstar_material_shading_model(src.reserved));
        for(unsigned k=0;k<5;++k){auto const& t=src.textures[k];if(!t.rgba8&&!t.width&&!t.height&&!t.data_bytes)continue;d.maps[k]=upload_material_texture(t,k==0||k==4);d.params.present[0]|=1u<<k;}
        dst->materials.push_back(std::move(d));
    }
    resident_meshes.emplace(m.mesh_key,std::move(dst));++resident_stats.mesh_uploads;
    resident_stats.source_upload_bytes+=uint64_t(m.vertex_count)*(96+8+4+8)+uint64_t(m.index_count)*4+uint64_t(m.group_count)*8+uint64_t(m.member_count)*4+uint64_t(m.edge_count)*16+uint64_t(m.color_count)*8+uint64_t(m.face_count)*4+uint64_t(m.triangle_count)*16;
}
void RendererState::resident_register_skin(NorthStarResidentSkinMesh const& m){
    if(resident_has(m.mesh_key))return;
    if(!m.mesh_key||!m.vertices||!m.indices||!m.sections||!m.vertex_count||
       !m.joint_count||m.joint_count>4096||!m.index_count||m.index_count%3||!m.section_count)
        throw std::invalid_argument("Invalid resident skin mesh");
    // D3D11 dispatch X is limited to 65535 groups.
    if(m.vertex_count>65535u*64u)throw std::invalid_argument("Resident skin dispatch range");
    resident_init();
    auto dst=std::make_unique<ResidentMesh>();
    dst->vertices=m.vertex_count;dst->joints=m.joint_count;dst->last=resident_frame;
    std::vector<Input> input(m.vertex_count);std::vector<std::array<float,2>> uv(m.vertex_count);
    for(uint32_t i=0;i<m.vertex_count;++i){
        auto const& v=m.vertices[i];auto& q=input[i];q={};
        for(float f:{v.x,v.y,v.z,v.nx,v.ny,v.nz,v.u,v.v})
            if(!std::isfinite(f))throw std::invalid_argument("Nonfinite resident skin vertex");
        q.p[0]=v.x;q.p[1]=v.y;q.p[2]=v.z;q.p[3]=1;
        q.n[0]=v.nx;q.n[1]=v.ny;q.n[2]=v.nz;uv[i]={v.u,v.v};
        float sum=0;
        for(unsigned k=0;k<8;++k){
            q.j[k]=v.joints[k];q.w[k]=v.weights[k];
            if(!std::isfinite(q.w[k])||q.w[k]<0||(q.w[k]>0&&q.j[k]>=m.joint_count))
                throw std::invalid_argument("Invalid resident skin weight");
            sum+=q.w[k];
        }
        if(std::abs(sum-1.f)>.01f)throw std::invalid_argument("Resident skin weight total");
    }
    for(uint32_t i=0;i<m.index_count;++i)if(m.indices[i]>=m.vertex_count)
        throw std::invalid_argument("Invalid resident skin index");
    dst->input=immutable(device.get(),input.data(),m.vertex_count);
    dst->uv=immutable(device.get(),uv.data(),m.vertex_count);
    dst->indices=buffer(device.get(),m.index_count,4,D3D11_BIND_INDEX_BUFFER,m.indices,false);
    for(uint32_t i=0;i<m.section_count;++i){
        auto const& sec=m.sections[i];range({sec.first_index,sec.index_count},m.index_count);
        auto const& policy=sec.material;auto const& src=policy.material;
        const bool wetness=policy.blend_mode==2&&northstar_material_shading_model(src.reserved)==5u;
        if(!sec.index_count||sec.index_count%3||(policy.blend_mode>1&&!wetness)||
           policy.graph_hlsl_bytes||policy.opacity!=1.f||
           !std::isfinite(policy.alpha_cutoff)||policy.alpha_cutoff<0||policy.alpha_cutoff>1)
            throw std::invalid_argument("Resident skin requires opaque/masked default PBR");
        for(float v:src.base_color)if(!std::isfinite(v)||v<0||v>1)throw std::invalid_argument("Resident skin tint");
        if(!std::isfinite(src.roughness)||!std::isfinite(src.metallic)||src.roughness<0||src.roughness>1||src.metallic<0||src.metallic>1)
            throw std::invalid_argument("Resident skin PBR factors");
        MaterialDraw d;d.first=sec.first_index;d.count=sec.index_count;d.blend_mode=policy.blend_mode;
        std::copy_n(src.base_color,4,d.params.base_color);
        d.params.factors[0]=src.roughness;d.params.factors[1]=src.metallic;d.params.factors[2]=src.unlit?1.f:0.f;d.params.factors[3]=float(northstar_material_shading_model(src.reserved));
        if(policy.blend_mode==1){
            auto prefix=northstarcpp::shaders::material_shader_prefix(nullptr,0,1,policy.alpha_cutoff);
            if(auto found=material_shader_cache.find(prefix);found!=material_shader_cache.end())d.shader_variant=found->second;
            else{
                std::string source="#define NS_D3D11_DYNAMIC_LIGHTS 1\n"+prefix+authored_material_shader;
                auto code=shader(source.c_str(),"material_ps","ps_4_0");
                auto program=std::make_shared<MaterialPixelVariant>();
                check(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,program->shader.put()),"Resident masked PS");
                d.shader_variant=program;material_shader_cache.emplace(prefix,std::move(program));
            }
        }
        for(unsigned k=0;k<5;++k){
            auto const& t=src.textures[k];if(!t.rgba8&&!t.width&&!t.height&&!t.data_bytes)continue;
            d.maps[k]=upload_material_texture(t,k==0||k==4);d.params.present[0]|=1u<<k;
        }
        dst->materials.push_back(std::move(d));
    }
    resident_meshes.emplace(m.mesh_key,std::move(dst));++resident_stats.mesh_uploads;
    resident_stats.source_upload_bytes+=uint64_t(m.vertex_count)*(96+8)+uint64_t(m.index_count)*4;
}
void RendererState::resident_submit(NorthStarDeformPose const& p){
    auto it=resident_meshes.find(p.mesh_key);if(it==resident_meshes.end()||!p.palette||p.joint_count!=it->second->joints||!p.entity_id)throw std::invalid_argument("Invalid resident pose");
    auto& m=*it->second;for(uint32_t k=0;k<p.joint_count*16;++k)if(!std::isfinite(p.palette[k]))throw std::invalid_argument("Invalid resident palette");
    for(float f:p.world)if(!std::isfinite(f))throw std::invalid_argument("Invalid resident transform");
    auto& slot=resident_poses[p.entity_id];
    if(!slot||slot->mesh_key!=p.mesh_key){
        auto q=std::make_unique<ResidentPose>();q->mesh_key=p.mesh_key;
        q->palette=buffer(device.get(),m.joints,64,D3D11_BIND_SHADER_RESOURCE);q->palette_srv=srv(device.get(),q->palette.Get(),m.joints);
        auto setup=[&](B& b,S& s,U& u,UINT count,UINT stride){b=buffer(device.get(),count,stride,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS);s=srv(device.get(),b.Get(),count);u=uav(device.get(),b.Get(),count);};
        if(m.groups)setup(q->skin,q->skin_srv,q->skin_uav,m.vertices,32);setup(q->final,q->final_srv,q->final_uav,m.vertices,32);
        if(std::getenv("NORTHSTARCPP_ENABLE_CHARACTER_HISTORY"))setup(q->previous,q->previous_srv,q->previous_uav,m.vertices,32);
        if(m.groups){S unused;setup(q->anchors,unused,q->anchors_uav,m.groups,16);setup(q->points,unused,q->points_uav,m.groups,16);}
        slot=std::move(q);
    }
    if(slot->last==resident_frame)throw std::invalid_argument("Duplicate resident entity");
    slot->previous_valid=slot->previous && slot->rendered!=UINT64_MAX && slot->rendered+1==resident_frame;
    if(slot->previous_valid){
        std::swap(slot->final,slot->previous);
        std::swap(slot->final_srv,slot->previous_srv);
        std::swap(slot->final_uav,slot->previous_uav);
        slot->previous_world=slot->world;
    }

    slot->last=m.last=resident_frame;std::copy_n(p.world,16,slot->world.data());
    context->UpdateSubresource(slot->palette.Get(),0,nullptr,p.palette,0,0);resident_stats.palette_upload_bytes+=uint64_t(p.joint_count)*64;
    resident_active.push_back(p.entity_id);
}
void RendererState::draw_resident_characters(){
    if(resident_active.empty())return;
    auto* ctx=context.get();
    for(auto id:resident_active){
        auto& p=*resident_poses.at(id);auto& m=*resident_meshes.at(p.mesh_key);
        uint32_t constants[8]={m.vertices,m.joints,0,0,0,0,0,0};
        ctx->UpdateSubresource(resident_settings.Get(),0,nullptr,constants,0,0);
        auto cb=resident_settings.Get();ctx->CSSetConstantBuffers(0,1,&cb);
        ID3D11ShaderResourceView* in[2]={m.input.Get(),p.palette_srv.Get()};auto u=m.groups?p.skin_uav.Get():p.final_uav.Get();
        ctx->CSSetShaderResources(0,2,in);ctx->CSSetUnorderedAccessViews(0,1,&u,nullptr);ctx->CSSetShader(resident_skin.Get(),nullptr,0);
        ctx->Dispatch((m.vertices+63)/64,1,1);++resident_stats.compute_dispatches;
        ID3D11ShaderResourceView* null_srvs[10]={};ID3D11UnorderedAccessView* null_uavs[3]={};
        ctx->CSSetUnorderedAccessViews(0,1,null_uavs,nullptr);ctx->CSSetShaderResources(0,2,null_srvs);
        if(m.groups){
        ID3D11ShaderResourceView* topo[8]={p.skin_srv.Get()};for(unsigned k=0;k<7;++k)topo[k+1]=m.topology[k].Get();
        ctx->CSSetShaderResources(0,8,topo);
        auto dispatch=[&](ID3D11ComputeShader* sh,uint32_t start,uint32_t n){
            Settings s{start,n,m.vertices,m.groups,.025f,1.5f,{0,0}};
            ctx->UpdateSubresource(resident_settings.Get(),0,nullptr,&s,0,0);
            ID3D11UnorderedAccessView* us[3]={p.anchors_uav.Get(),p.points_uav.Get(),p.final_uav.Get()};
            ctx->CSSetUnorderedAccessViews(0,3,us,nullptr);ctx->CSSetShader(sh,nullptr,0);ctx->Dispatch((n+63)/64,1,1);
            ctx->CSSetUnorderedAccessViews(0,3,null_uavs,nullptr);++resident_stats.compute_dispatches;
        };
        dispatch(resident_anchor.Get(),0,m.groups);
        static const bool legacy=std::getenv("NORTHSTARCPP_DEFORMATION_LEGACY_DISPATCH")!=nullptr;
        if(legacy) {
            for(unsigned i=0;i<24;++i)for(size_t k=0;k<m.colors.size();++k){auto c=m.colors[i%2?m.colors.size()-1-k:k];dispatch(resident_project.Get(),c.start,c.count);}
        }else{
            auto color=m.color_srv.Get();ctx->CSSetShaderResources(10,1,&color);
            Settings s{24,uint32_t(m.colors.size()),m.vertices,m.groups,.025f,1.5f,{0,0}};
            ctx->UpdateSubresource(resident_settings.Get(),0,nullptr,&s,0,0);
            ID3D11UnorderedAccessView* us[3]={p.anchors_uav.Get(),p.points_uav.Get(),p.final_uav.Get()};
            ctx->CSSetUnorderedAccessViews(0,3,us,nullptr);ctx->CSSetShader(resident_fused.Get(),nullptr,0);
            ctx->Dispatch(1,1,1);++resident_stats.compute_dispatches;
            ctx->CSSetUnorderedAccessViews(0,3,null_uavs,nullptr);ctx->CSSetShaderResources(10,1,null_srvs);
        }
        dispatch(resident_finish.Get(),0,m.vertices);ctx->CSSetShaderResources(0,8,null_srvs);
        }
        ctx->CSSetShader(nullptr,nullptr,0);
        ctx->UpdateSubresource(resident_world.Get(),0,nullptr,p.world.data(),0,0);
        ID3D11Buffer* camera_cb=authored_camera.get(),*world_cb=resident_world.Get();
        ctx->VSSetConstantBuffers(4,1,&camera_cb);ctx->VSSetConstantBuffers(5,1,&world_cb);
        ctx->IASetInputLayout(nullptr);ctx->IASetIndexBuffer(m.indices.Get(),DXGI_FORMAT_R32_UINT,0);ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11ShaderResourceView* src[2]={p.final_srv.Get(),m.uv.Get()};
        ctx->VSSetShaderResources(8,2,src);ctx->VSSetShader(resident_vs.Get(),nullptr,0);
        ctx->PSSetShader(authored_ps.get(),nullptr,0);ctx->PSSetConstantBuffers(0,1,&camera_cb);
        auto* mat=authored_material.get();ctx->PSSetConstantBuffers(1,1,&mat);
        upload_dynamic_lights();auto* lights=dynamic_light_buffer.get();ctx->PSSetConstantBuffers(3,1,&lights);
        auto* sampler=sky_sampler.get();ctx->PSSetSamplers(0,1,&sampler);ctx->OMSetDepthStencilState(nullptr,0);ctx->OMSetBlendState(nullptr,nullptr,0xffffffffu);
        for(auto const& d:m.materials){if(d.blend_mode==2)continue;ctx->PSSetShader(d.shader_variant?d.shader_variant->shader.get():authored_ps.get(),nullptr,0);ID3D11ShaderResourceView* images[5]={};for(unsigned k=0;k<5;++k)if(d.maps[k])images[k]=d.maps[k]->view.get();ctx->PSSetShaderResources(0,5,images);ctx->UpdateSubresource(mat,0,nullptr,&d.params,0,0);ctx->DrawIndexed(d.count,d.first,0);++resident_stats.indexed_draws;}
        ctx->VSSetShaderResources(8,2,null_srvs);ctx->PSSetShaderResources(0,5,null_srvs);
    }
}
// Thin, depth-tested ocular shells only. Opaque geometry has already
// written depth. No duplicate compute dispatch, vertex upload or skinning.
void RendererState::snapshot_eye_scene(){
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Resource> color_source,depth_source;
    render_target->GetResource(&color_source);
    depth->GetResource(&depth_source);
    if(!eye_optics_ps){
        std::string source="#define NS_D3D11_DYNAMIC_LIGHTS 1\n#define NS_EYE_OPTICS 1\n";
        if(std::getenv("NORTHSTARCPP_QA_CHARACTER_SHADING")&&std::getenv("NORTHSTARCPP_QA_EYE_OPTICS_NO_REFRACTION"))
            source+="#define NS_EYE_OPTICS_NO_REFRACTION 1\n";
        source+=authored_material_shader;
        ComPtr<ID3DBlob> code,errors;
        auto hr=D3DCompile(source.data(),source.size(),"NorthStar Eye Optics",nullptr,nullptr,
            "material_ps","ps_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors);
        if(FAILED(hr)&&errors)throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
        check(hr,"Compile Eye Optics PS");
        check(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&eye_optics_ps),"Create Eye Optics PS");
    }
    if(!eye_color_copy||eye_copy_width!=width||eye_copy_height!=height){
        // Recreate on resize, no per-frame texture allocation.
        eye_color_srv.Reset();eye_depth_srv.Reset();eye_color_copy.Reset();eye_depth_copy.Reset();
        D3D11_TEXTURE2D_DESC d{};d.Width=width;d.Height=height;d.MipLevels=1;d.ArraySize=1;
        d.SampleDesc.Count=1;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        check(device->CreateTexture2D(&d,nullptr,&eye_color_copy),"Eye scene color snapshot");
        check(device->CreateShaderResourceView(eye_color_copy.Get(),nullptr,&eye_color_srv),"Eye color SRV");
        d.Format=DXGI_FORMAT_R24G8_TYPELESS;
        check(device->CreateTexture2D(&d,nullptr,&eye_depth_copy),"Eye scene depth snapshot");
        D3D11_SHADER_RESOURCE_VIEW_DESC v{};v.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        v.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
        check(device->CreateShaderResourceView(eye_depth_copy.Get(),&v,&eye_depth_srv),"Eye depth SRV");
        eye_copy_width=width;eye_copy_height=height;
    }
    // Neither the source nor the copies may be bound for writing while copied.
    ID3D11ShaderResourceView* none[2]={};
    context->PSSetShaderResources(10,2,none);
    context->OMSetRenderTargets(0,nullptr,nullptr);
    context->CopyResource(eye_color_copy.Get(),color_source.Get());
    context->CopyResource(eye_depth_copy.Get(),depth_source.Get());
    auto* target=render_target.get();context->OMSetRenderTargets(1,&target,depth.get());
}
void RendererState::draw_resident_wetness(float eye_x,float eye_y,float eye_z){
    std::vector<uint64_t> visible;
    for(auto id:resident_active){
        auto const& m=*resident_meshes.at(resident_poses.at(id)->mesh_key);
        if(std::any_of(m.materials.begin(),m.materials.end(),
            [](auto const& d){return d.blend_mode==2;}))visible.push_back(id);
    }
    if(visible.empty())return;
    const bool optics=std::getenv("NORTHSTARCPP_EXPERIMENTAL_EYE_OPTICS")!=nullptr;
    if(optics)snapshot_eye_scene();
    auto dist=[&](uint64_t id){
        auto const& w=resident_poses.at(id)->world;
        float x=w[12]-eye_x,y=w[13]-eye_y,z=w[14]-eye_z;
        return x*x+y*y+z*z;
    };
    std::stable_sort(visible.begin(),visible.end(),[&](auto a,auto b){return dist(a)>dist(b);});
    auto* ctx=context.get();
    ctx->OMSetDepthStencilState(material_transparent_depth.get(),0);
    ctx->OMSetBlendState(material_alpha_blend.get(),nullptr,0xffffffffu);
    auto* camera_cb=authored_camera.get();auto* world_cb=resident_world.Get();
    auto* mat=authored_material.get();auto* sampler=sky_sampler.get();
    ctx->VSSetConstantBuffers(4,1,&camera_cb);ctx->VSSetConstantBuffers(5,1,&world_cb);
    ctx->PSSetConstantBuffers(0,1,&camera_cb);ctx->PSSetConstantBuffers(1,1,&mat);
    ctx->PSSetSamplers(0,1,&sampler);
    ctx->IASetInputLayout(nullptr);ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(resident_vs.Get(),nullptr,0);
    ctx->PSSetShader(optics?eye_optics_ps.Get():authored_ps.get(),nullptr,0);
    if(optics){ID3D11ShaderResourceView* inputs[2]={eye_color_srv.Get(),eye_depth_srv.Get()};
        ctx->PSSetShaderResources(10,2,inputs);}

    for(auto id:visible){
        auto const& p=*resident_poses.at(id);auto const& m=*resident_meshes.at(p.mesh_key);
        ctx->UpdateSubresource(resident_world.Get(),0,nullptr,p.world.data(),0,0);
        ctx->IASetIndexBuffer(m.indices.Get(),DXGI_FORMAT_R32_UINT,0);
        ID3D11ShaderResourceView* src[2]={p.final_srv.Get(),m.uv.Get()};
        ctx->VSSetShaderResources(8,2,src);
        for(auto const& d:m.materials)if(d.blend_mode==2){
            ID3D11ShaderResourceView* maps[5]={};
            for(unsigned k=0;k<5;++k)if(d.maps[k])maps[k]=d.maps[k]->view.get();
            ctx->PSSetShaderResources(0,5,maps);
            ctx->UpdateSubresource(mat,0,nullptr,&d.params,0,0);
            ctx->DrawIndexed(d.count,d.first,0);++resident_stats.indexed_draws;
        }
    }
    ID3D11ShaderResourceView* none[5]={};
    ctx->VSSetShaderResources(8,2,none);ctx->PSSetShaderResources(0,5,none);
    if(optics)ctx->PSSetShaderResources(10,2,none);
    ctx->OMSetBlendState(nullptr,nullptr,0xffffffffu);ctx->OMSetDepthStencilState(nullptr,0);
}
void RendererState::capture_frame(){
    resident_capture_requested=false;
    resident_capture_pixels.clear();resident_capture_w=resident_capture_h=0;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> back,copy;
    check(swap_chain->GetBuffer(0,IID_PPV_ARGS(&back)),"Capture D3D11 back buffer");
    D3D11_TEXTURE2D_DESC desc{};back->GetDesc(&desc);
    if(desc.Format!=DXGI_FORMAT_R8G8B8A8_UNORM||desc.Width>3840||desc.Height>2160)
        throw std::runtime_error("Unsupported D3D11 capture format");
    desc.BindFlags=desc.MiscFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&desc,nullptr,&copy),"Capture staging buffer");
    std::vector<uint8_t> pixels(size_t(desc.Width)*desc.Height*4);
    context->CopyResource(copy.Get(),back.Get());D3D11_MAPPED_SUBRESOURCE m{};
    check(context->Map(copy.Get(),0,D3D11_MAP_READ,0,&m),"Capture readback");
    for(uint32_t y=0;y<desc.Height;++y)std::memcpy(pixels.data()+size_t(y)*desc.Width*4,static_cast<uint8_t const*>(m.pData)+size_t(y)*m.RowPitch,size_t(desc.Width)*4);
    context->Unmap(copy.Get(),0);
    resident_capture_w=desc.Width;resident_capture_h=desc.Height;resident_capture_pixels.swap(pixels);
}

void RendererState::resident_readback(uint64_t entity,NorthStarMaterialVertex* out,uint32_t count,bool previous){
    auto const& q=*resident_poses.at(entity);auto const& m=*resident_meshes.at(q.mesh_key);
    if(q.rendered!=resident_frame||count!=m.vertices||(previous&&!q.previous_valid))
        throw std::invalid_argument("No current resident output or incorrect vertex count");
    auto read=[&](ID3D11Buffer* source,void* dst,size_t bytes){
        D3D11_BUFFER_DESC d{};source->GetDesc(&d);
        if(d.ByteWidth!=bytes)throw std::logic_error("Resident readback size");
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.MiscFlags=0;d.StructureByteStride=0;
        B staging;check(device->CreateBuffer(&d,nullptr,&staging),"Create resident staging");
        context->CopyResource(staging.Get(),source);
        D3D11_MAPPED_SUBRESOURCE data{};check(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&data),"Map resident staging");
        std::memcpy(dst,data.pData,bytes);context->Unmap(staging.Get(),0);
    };
    std::vector<std::array<float,8>> values(count);
    read(previous?q.previous.Get():q.final.Get(),values.data(),size_t(count)*32);
    Microsoft::WRL::ComPtr<ID3D11Resource> uv_resource;m.uv->GetResource(&uv_resource);
    B uv_buffer;check(uv_resource.As(&uv_buffer),"Resident UV resource");
    std::vector<std::array<float,2>> uv(count);read(uv_buffer.Get(),uv.data(),size_t(count)*8);
    auto const& world=previous?q.previous_world:q.world;
    for(uint32_t i=0;i<count;++i){
        auto const& v=values[i];auto& o=out[i];
        auto transform=[&](unsigned j,unsigned base,bool position){
            return v[base]*world[j]+v[base+1]*world[4+j]+v[base+2]*world[8+j]+(position?world[12+j]:0.f);
        };
        o.x=transform(0,0,true);o.y=transform(1,0,true);o.z=transform(2,0,true);
        o.nx=transform(0,4,false);o.ny=transform(1,4,false);o.nz=transform(2,4,false);
        auto length=std::sqrt(o.nx*o.nx+o.ny*o.ny+o.nz*o.nz);
        if(length>1.e-6f){o.nx/=length;o.ny/=length;o.nz/=length;}
        o.u=uv[i][0];o.v=uv[i][1];
    }
}

}
