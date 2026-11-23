#include "renderer_private.hpp"

namespace northstarcpp::render::d3d12::detail {

void RendererState::draw_translucent_materials(
    const northstarcpp::math::float3& focus,
    const northstarcpp::math::float3& forward) {
    if(material_draws.empty())return;
    // Preserve depth-test and depth-write-disabled alpha state while globally
    // sorting all translucent triangles by view distance (far -> near).
    // Material submission order alone is not a physically valid alpha order.
    translucent_draw_scratch.clear();
    translucent_pipeline_scratch.resize(material_draws.size());
    for(UINT batch=0;batch<material_draws.size();++batch) {
        auto const& draw=material_draws[batch];
        if(draw.blend_mode<2u)continue;
        auto* pipeline=hot_pipeline(batch);
        if(!pipeline)pipeline=draw.variant_pipeline.Get();
        if(!pipeline)continue;
        translucent_pipeline_scratch[batch]=pipeline;
        if(std::size_t(draw.first)+draw.count>material_cpu_vertices.size())
            throw std::logic_error("D3D12 translucent source vertex bounds");
        for(UINT first=draw.first;first+2u<draw.first+draw.count;first+=3u) {
            auto const& a=material_cpu_vertices[first];
            auto const& b=material_cpu_vertices[first+1u];
            auto const& c=material_cpu_vertices[first+2u];
            const float x=(a.x+b.x+c.x)/3.f-focus.x;
            const float y=(a.y+b.y+c.y)/3.f-focus.y;
            const float z=(a.z+b.z+c.z)/3.f-focus.z;
            const float depth=x*forward.x+y*forward.y+z*forward.z;
            translucent_draw_scratch.emplace_back(depth,batch,first);
        }
    }
    if(translucent_draw_scratch.empty())return;
    sort_translucent_triangles(translucent_draw_scratch,translucent_sort_scratch);
    ID3D12DescriptorHeap* heaps[]{material_srv_heap.Get()};
    commands->SetDescriptorHeaps(1,heaps);
    commands->SetGraphicsRootSignature(material_signature.Get());
    commands->SetGraphicsRootConstantBufferView(
        0,material_camera_gpu->GetGPUVirtualAddress());
    commands->IASetVertexBuffers(0,1,&material_vertex_view);
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto base=material_srv_heap->GetGPUDescriptorHandleForHeapStart();
    constexpr UINT invalid_batch=~0u;
    UINT current=invalid_batch,first=0u,count=0u;
    auto flush=[&]() {
        if(count)commands->DrawInstanced(count,1,first,0);
    };
    for(auto const& triangle:translucent_draw_scratch) {
        if(current==triangle.draw_id && triangle.first==first+count) {
            count+=3u;
            continue;
        }
        flush();
        if(current!=triangle.draw_id) {
            current=triangle.draw_id;
            auto handle=base;
            handle.ptr+=UINT64(current*5u)*material_descriptor_increment;
            commands->SetPipelineState(translucent_pipeline_scratch[current]);
            commands->SetGraphicsRootConstantBufferView(1,
                material_constant_gpu->GetGPUVirtualAddress()+
                    UINT64(current)*256u);
            commands->SetGraphicsRootDescriptorTable(2,handle);
        }
        first=triangle.first;
        count=3u;
    }
    flush();
}

} // namespace northstarcpp::render::d3d12::detail
