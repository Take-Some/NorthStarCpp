// NorthStarCpp GPU present pass вЂ” independent translation unit.
#include "renderer_private.hpp"
#include <cstdlib>
namespace northstarcpp::render::d3d12::detail {
void RendererState::record_present_pass(FramePassContext& context) {
    auto const& frame=context.frame;
    auto const& matrix=context.matrix;
    auto const& focus=context.focus;
    auto const& camera_forward=context.camera_forward;
    auto const& csm=context.csm;
    auto const& vertices=context.vertices;
    auto const grid=context.grid;
    auto const hud_tri_start=context.hud_tri_start;
    auto const hud_line_start=context.hud_line_start;
    auto const index=context.index;
    auto const has_deferred_geometry=context.has_deferred_geometry;
    auto& states=context.states;
    auto const rtv=context.rtv;
    auto const scene_rtv=context.scene_rtv;
    auto const dsv=context.dsv;
    auto const viewport=context.viewport;
    auto const scissors=context.scissors;
        if(hud_tri_start<hud_line_start||hud_line_start<vertices.size()) {
            commands->SetGraphicsRootSignature(signature.Get());
            commands->SetGraphicsRootConstantBufferView(
                0,hud_camera->GetGPUVirtualAddress());
            if(hud_line_start>hud_tri_start) {
                commands->SetPipelineState(hud_triangles_pso.Get());
                commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                commands->DrawInstanced(hud_line_start-hud_tri_start,1,hud_tri_start,0);
            }
            if(vertices.size()>hud_line_start) {
                commands->SetPipelineState(hud_lines_pso.Get());
                commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
                commands->DrawInstanced(UINT(vertices.size())-hud_line_start,1,hud_line_start,0);
            }
        }
        // Screen-space engine.ui is composited after scene tonemapping and HUD.
        // The UI texture is independent from world lighting and depth.
        record_ui_pass(context);
        if(timestamp_heap) {
            commands->EndQuery(timestamp_heap.Get(),
                D3D12_QUERY_TYPE_TIMESTAMP,4);
            commands->ResolveQueryData(timestamp_heap.Get(),
                D3D12_QUERY_TYPE_TIMESTAMP,0,timestamp_count,
                timestamp_readback.Get(),0);
        }
        if(material_timing_heap && material_timing_count &&
           material_timing_readback) {
            commands->ResolveQueryData(material_timing_heap.Get(),
                D3D12_QUERY_TYPE_TIMESTAMP,0,2u*material_timing_count,
                material_timing_readback.Get(),0);
        }
        // Copy the actual rendered back buffer into a row-aligned READBACK
        // heap before transitioning it back to PRESENT.
        ComPtr<ID3D12Resource> pixels;
        ComPtr<ID3D12Resource> motion_pixel;
        const char* const motion_probe_env=
            velocity_enabled?std::getenv("NORTHSTARCPP_D3D12_VELOCITY_PROBE"):nullptr;
        const bool motion_probe=motion_probe_env&&motion_probe_env[0]=='1'&&
                                motion_probe_env[1]==0&&frame.verify_pixels;
        UINT pitch=0;
        if(frame.verify_pixels || capture_pending) {
            pitch=(width*4u+255u)&~255u;
            const bool emissive_qa=capture_pending && !frame.verify_pixels &&
                has_deferred_geometry && gbuffer[2] &&
                std::getenv("NORTHSTARCPP_QA_LIGHTNING_GPU_CAPTURE_BMP");
            capture_emissive_pitch=emissive_qa?((width*8u+255u)&~255u):0u;
            capture_emissive_offset=emissive_qa?
                ((UINT64(pitch)*height+511u)&~UINT64(511u)):0u;
            auto buffer_desc=memory(emissive_qa?
                capture_emissive_offset+UINT64(capture_emissive_pitch)*height:
                UINT64(pitch)*height);
            auto readback_heap=heap(D3D12_HEAP_TYPE_READBACK);
            check(device->CreateCommittedResource(&readback_heap,D3D12_HEAP_FLAG_NONE,
                &buffer_desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
                IID_PPV_ARGS(&pixels)),"Allocate D3D12 pixel readback");
            states.transition(commands.Get(),backs[index].Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource=backs[index].Get();
            src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource=pixels.Get();
            dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint.Footprint.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
            dst.PlacedFootprint.Footprint.Width=width;
            dst.PlacedFootprint.Footprint.Height=height;
            dst.PlacedFootprint.Footprint.Depth=1;
            dst.PlacedFootprint.Footprint.RowPitch=pitch;
            commands->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            if(emissive_qa) {
                states.transition(commands.Get(),gbuffer[2].Get(),
                    D3D12_RESOURCE_STATE_COPY_SOURCE);
                src.pResource=gbuffer[2].Get();
                dst.PlacedFootprint.Offset=capture_emissive_offset;
                dst.PlacedFootprint.Footprint.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
                dst.PlacedFootprint.Footprint.RowPitch=capture_emissive_pitch;
                commands->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
                states.transition(commands.Get(),gbuffer[2].Get(),
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            }
        }
        if(motion_probe) {
            auto desc=memory(256u);
            auto heap_properties=heap(D3D12_HEAP_TYPE_READBACK);
            check(device->CreateCommittedResource(
                &heap_properties,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
                IID_PPV_ARGS(&motion_pixel)),
                "Allocate D3D12 motion pixel readback");
            states.transition(commands.Get(),motion_surface.Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource=motion_surface.Get();
            source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource=motion_pixel.Get();
            destination.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            destination.PlacedFootprint.Footprint.Format=DXGI_FORMAT_R16G16_FLOAT;
            destination.PlacedFootprint.Footprint.Width=1;
            destination.PlacedFootprint.Footprint.Height=1;
            destination.PlacedFootprint.Footprint.Depth=1;
            destination.PlacedFootprint.Footprint.RowPitch=256;
            D3D12_BOX center{width/2,height/2,0,width/2+1,height/2+1,1};
            commands->CopyTextureRegion(&destination,0,0,0,&source,&center);
            states.transition(commands.Get(),motion_surface.Get(),
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        states.transition(commands.Get(),backs[index].Get(),
            D3D12_RESOURCE_STATE_PRESENT);
        check(commands->Close(),"Close D3D12 command list");
        ID3D12CommandList* lists[]={commands.Get()};
        queue->ExecuteCommandLists(1,lists);
        // VSync defaults to on for normal gameplay/editor. Benchmarks may
        // explicitly disable the presentation interval without modifying
        // geometry, shader quality, or frame simulation. No tearing-specific
        // DXGI flags are used (windowed swapchains remain valid).
        static const bool benchmark_vsync_off=[] {
            auto const* value=std::getenv("NORTHSTARCPP_RENDER_VSYNC");
            return value && value[0]=='0' && value[1]=='\0';
        }();
        check(swapchain->Present(benchmark_vsync_off?0u:1u,0),
              "Present D3D12 frame");
        if(hdr_enabled) {
            exposure_history_valid=true;
            exposure_frame_index^=1u;
        }
        // ResolveQueryData belongs to this queue submission. Publish a ticket
        // without waiting so diagnostics can poll safely even before the next
        // frame's existing allocator/resource fence.
        const bool timing_submitted=timestamp_heap && timestamp_readback;
        const bool material_timing_submitted=material_timing_heap && material_timing_readback;
        if(timing_submitted || material_timing_submitted) {
            const auto ticket=++fence_value;
            check(queue->Signal(fence.Get(),ticket),"Signal D3D12 timestamp readback");
            timing_readback_fence=ticket;
        }
        timestamp_pending=timing_submitted;
        resident_timing_frame=resident_frame;resident_timing_instances=uint32_t(resident_active.size());
        material_timing_pending=material_timing_submitted;
        if(capture_pending && !frame.verify_pixels) {
            if(width>3840u || height>2160u || !width || !height)
                throw std::runtime_error("Capture dimensions exceed bounded GPU readback");
            // Keep the READBACK heap alive until the direct-queue fence
            // retires. No CPU wait, Map or memcpy on the render path.
            capture_readback=pixels;
            capture_pitch=pitch;
            capture_width=width;
            capture_height=height;
            capture_fence_value=++fence_value;
            check(queue->Signal(fence.Get(),capture_fence_value),
                  "Signal D3D12 asynchronous readback fence");
            capture_inflight=true;
            capture_pending=false;
        }
        if(frame.verify_pixels || capture_pending) {
            wait();
            // Tonemapping/exposure can legitimately brighten the clear color,
            // so pixel thresholds alone cannot distinguish an empty scene.
            // Reject truly empty submissions independently of SDR luminance.
            if(frame.count==0 && mesh_vertices.empty() && material_draws.empty() &&
               !sky_index_count && !frame.player_max_health &&
               frame.verify_pixels!=7u && frame.verify_pixels!=8u &&
               frame.verify_pixels!=9u && frame.verify_pixels!=10u && frame.verify_pixels!=11u)
                throw std::runtime_error("GPU scene acceptance requires visible content");
            if(frame.verify_pixels)
                verify_readback(pixels.Get(),pitch,frame.verify_pixels);
            if(capture_pending) {
                if(width>3840u || height>2160u || !width || !height)
                    throw std::runtime_error("Capture dimensions exceed bounded GPU readback");
                std::vector<std::uint8_t> rgba(std::size_t(width)*height*4u);
                void* raw=nullptr;
                D3D12_RANGE read_range{0,std::size_t(pitch)*height};
                check(pixels->Map(0,&read_range,&raw),
                      "Map project thumbnail GPU readback");
                for(UINT row=0;row<height;++row){
                    std::memcpy(rgba.data()+std::size_t(row)*width*4u,
                        static_cast<const std::uint8_t*>(raw)+std::size_t(row)*pitch,
                        std::size_t(width)*4u);
                }
                D3D12_RANGE const no_writes{0,0};
                pixels->Unmap(0,&no_writes);
                capture_width=width;
                capture_height=height;
                capture_rgba.swap(rgba);
                capture_pending=false;
            }
            if(motion_probe) {
                void* mapped=nullptr;
                check(motion_pixel->Map(0,nullptr,&mapped),
                    "Map D3D12 motion pixel");
                const auto* values=static_cast<const std::uint16_t*>(mapped);
                std::fprintf(stderr,
                    "[NorthStar][D3D12][Motion] center half_bits_x=%u half_bits_y=%u\n",
                    unsigned(values[0]),unsigned(values[1]));
                motion_pixel->Unmap(0,nullptr);
            }
        }}
} // namespace northstarcpp::render::d3d12::detail
