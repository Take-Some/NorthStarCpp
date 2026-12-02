// GPU Sky QA: native set_sky() + real framebuffer readback when supported.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <northstarcpp/module.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_capture_api.h>
#include <northstarcpp/render_sky_api.h>
#include <northstarcpp/render_sky_layers_api.h>
#include <northstarcpp/render_materials_api.h>
#include <northstarcpp/render_preview_api.h>
#include <algorithm>
#include <array>
#include <northstarcpp/sky_environment.hpp>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

static void require(bool ok,const char* why){
    if(!ok)throw std::runtime_error(why);
}
static std::uint64_t changed(std::vector<std::uint8_t> const& a,
                            std::vector<std::uint8_t> const& b) {
    require(a.size()==b.size(),"GPU frame sizes differ");
    std::uint64_t n=0;
    for(std::size_t i=0;i<a.size();i+=4)
        n+=(std::abs(int(a[i])-int(b[i]))+
            std::abs(int(a[i+1])-int(b[i+1]))+
            std::abs(int(a[i+2])-int(b[i+2]))>9);
    return n;
}
static void check_world_cloud_shadows(
    NorthStarModuleQuery query,NorthStarRenderApi const& gpu,void* state,
    NorthStarRenderCaptureApi const& capture,NorthStarRenderSkyApi const& sky,
    NorthStarRenderSkyLayersApi const& cloud_layers) {
    auto* materials_ext=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,
        NORTHSTARCPP_RENDER_MATERIALS_MODULE_ABI);
    auto* preview_ext=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,
        NORTHSTARCPP_RENDER_PREVIEW_MODULE_ABI);
    require(materials_ext && preview_ext,"Missing cloud shadow fixture extensions");
    auto const& materials=*static_cast<const NorthStarRenderMaterialsApi*>(materials_ext->api);
    auto const& preview=*static_cast<const NorthStarRenderPreviewApi*>(preview_ext->api);
    // A kilometre-scale, opaque PBR receiver exposes the moving shadow field.
    constexpr std::array<NorthStarMaterialVertex,6> plane{{
        {-1900.f,0.f,-900.f,0.f,1.f,0.f,0.f,0.f},
        {-1900.f,0.f,4600.f,0.f,1.f,0.f,0.f,1.f},
        { 1900.f,0.f,4600.f,0.f,1.f,0.f,1.f,1.f},
        {-1900.f,0.f,-900.f,0.f,1.f,0.f,0.f,0.f},
        { 1900.f,0.f,4600.f,0.f,1.f,0.f,1.f,1.f},
        { 1900.f,0.f,-900.f,0.f,1.f,0.f,1.f,0.f},
    }};
    NorthStarMaterialBatch ground{};
    ground.vertices=plane.data();
    ground.vertex_count=static_cast<std::uint32_t>(plane.size());
    ground.base_color[0]=.75f;ground.base_color[1]=.14f;
    ground.base_color[2]=.06f;ground.base_color[3]=1.f;
    ground.roughness=.82f;
    require(materials.set_batches(state,&ground,1),"Cannot submit weather receiver");

    NorthStarRenderFrame frame{};
    frame.selected=-1;
    frame.camera_override=1;
    frame.camera_y=820.f;
    frame.camera_pitch=-.67f;
    frame.camera_fov_y_degrees=66.f;
    frame.camera_near_clip=1.f;
    frame.camera_far_clip=7000.f;
    NorthStarGpuSkyUniforms climate{};
    climate.flags[0]=climate.flags[1]=climate.flags[3]=1.f;
    climate.sun_direction[0]=.48f;
    climate.sun_direction[1]=.8f;
    climate.sun_direction[2]=.36f;
    climate.atmosphere[0]=1.f;
    climate.atmosphere[2]=1.f;
    climate.wind_world[0]=.52f;
    climate.wind_world[1]=1.75f;
    climate.wind_world[3]=1.f;
    auto draw=[&] {
        require(sky.set_uniforms(state,&climate),"Cannot set GPU weather");
        require(gpu.draw(state,&frame),"Cannot warm the weather receiver");
        require(capture.request(state),"Cannot request weather capture");
        require(gpu.draw(state,&frame),"Cannot render the weather receiver");
        std::uint32_t width=0,height=0;
        for(int i=0;i<400 && width==0;++i) {
            if(capture.read(state,nullptr,0,&width,&height))break;
            Sleep(2);
        }
        require(width>100 && height>100,"Weather capture did not complete");
        std::vector<std::uint8_t> pixels(std::size_t(width)*height*4u);
        require(capture.read(state,pixels.data(),std::uint32_t(pixels.size()),
            &width,&height),"Cannot read weather capture");
        return pixels;
    };
    auto const clear=draw();
    climate.cloud[0]=.96f;
    auto const overcast=draw();
    unsigned receivers=0,darkened=0;
    for(std::size_t i=0;i<clear.size();i+=4) {
        if(clear[i]<50 || clear[i]<clear[i+1]+22 || clear[i]<clear[i+2]+22)continue;
        ++receivers;
        darkened+=int(clear[i])-int(overcast[i])>6;
    }
    require(receivers>8000,"Opaque PBR weather receiver missing from GPU capture");
    require(darkened>1000,"Cloud cover failed to affect direct light on opaque geometry");

    NorthStarGpuCloudLayers profile{};
    float const heights[3][2]{{1.7f,4.9f},{7.1f,8.35f},{3.45f,4.9f}};
    for(unsigned i=0;i<3;++i) {
        profile.geometry[i][0]=heights[i][0];
        profile.geometry[i][1]=heights[i][1];
        profile.geometry[i][2]=1.f;
        profile.geometry[i][3]=1.7f;
        profile.dynamics[i][2]=1.f;
    }
    require(cloud_layers.set_layers(state,&profile),"Cannot submit inactive cloud layers");
    require(changed(clear,draw())<25,"Inactive authored cloud decks cast shadows");
    profile.dynamics[0][3]=1.f;
    profile.dynamics[0][1]=1.65f;
    require(cloud_layers.set_layers(state,&profile),"Cannot submit low cloud deck");
    auto const east=draw();
    profile.geometry[0][2]=.22f;
    require(cloud_layers.set_layers(state,&profile),"Cannot submit scattered shadow coverage");
    auto const scattered=draw();
    unsigned coverage_delta=0;
    for(std::size_t i=0;i<clear.size();i+=4) {
        if(clear[i]<50 || clear[i]<clear[i+1]+22 || clear[i]<clear[i+2]+22)continue;
        coverage_delta+=int(scattered[i])-int(east[i])>6;
    }
    require(coverage_delta>1000,"Expanding the cloud deck did not darken the ground");
    profile.geometry[0][2]=1.f;
    profile.dynamics[0][1]=-1.65f;
    require(cloud_layers.set_layers(state,&profile),"Cannot reverse cloud wind");
    auto const west=draw();
    auto const wind_delta=changed(east,west);
    require(wind_delta>1000,"Opposite wind vectors left world cloud shadows unchanged");
    profile.geometry[0][0]+=2.8f;
    profile.geometry[0][1]+=2.8f;
    require(cloud_layers.set_layers(state,&profile),"Cannot raise cloud deck");
    auto const height_delta=changed(west,draw());
    require(height_delta>1000,"Cloud altitude did not move projected shadows");

    require(preview.set_enabled(state,NORTHSTARCPP_PREVIEW_ALL & ~NORTHSTARCPP_PREVIEW_SHADOWS),
        "Cannot toggle cloud shadow preview");
    require(changed(clear,draw())<25,"Disabling preview shadows changed unshadowed light");
    require(preview.set_enabled(state,NORTHSTARCPP_PREVIEW_ALL),
        "Cannot restore weather preview controls");
    require(cloud_layers.set_layers(state,nullptr),"Cannot reset authored cloud decks");
    climate.sun_direction[1]=-.8f;
    auto const overcast_night=draw();
    climate.cloud[0]=0.f;
    auto const clear_night=draw();
    require(changed(overcast_night,clear_night)<25,
        "Cloud shadow altered ambient lighting after sunset");
    require(changed(clear,clear_night)>8000,
        "Opaque world still received daylight with the sun below the horizon");
    std::printf("WORLD_CLOUD_SHADOW_GPU receiver=%u darkened=%u coverage=%u wind=%llu altitude=%llu\n",
        receivers,darkened,coverage_delta,static_cast<unsigned long long>(wind_delta),
        static_cast<unsigned long long>(height_delta));
}

int main(int argc,char** argv) {
    if(argc<2||argc>7)return 2;
    bool gpu_uniform_test=false,warp=false,view_sweep=false,save_sky=false,volume_sweep=false,cloud_layer_test=false;
    bool world_cloud_shadows=false;
    for(int i=2;i<argc;++i) {
        if(std::string(argv[i])=="--warp")warp=true;
        else if(std::string(argv[i])=="--view-sweep")view_sweep=true;
        else if(std::string(argv[i])=="--save-sky")save_sky=true;
        else if(std::string(argv[i])=="--gpu-uniforms")gpu_uniform_test=true;
        else if(std::string(argv[i])=="--volume-sweep")volume_sweep=true;
        else if(std::string(argv[i])=="--cloud-layers")cloud_layer_test=true;
        else if(std::string(argv[i])=="--world-cloud-shadows")world_cloud_shadows=true;
        else return 2;
    }
    HMODULE dll=nullptr;HWND window=nullptr;void* ctx=nullptr;
    const NorthStarRenderApi* gpu=nullptr;
    const NorthStarModule* mod=nullptr;
    const wchar_t* cls=L"NorthStarSkyGpuSmoke";
    bool registered=false;
    auto cleanup=[&]{
        if(ctx&&gpu)gpu->destroy(ctx);
        if(window)DestroyWindow(window);
        if(registered)UnregisterClassW(cls,GetModuleHandleW(nullptr));
        if(dll)FreeLibrary(dll);
    };
    try {
        dll=LoadLibraryW(std::filesystem::path(argv[1]).wstring().c_str());
        require(dll!=nullptr,"Cannot load GPU provider");
        auto query=reinterpret_cast<NorthStarModuleQuery>(
            GetProcAddress(dll,"northstar_module_query"));
        require(query!=nullptr,"Missing module query");
        mod=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_ABI);
        require(mod && mod->api,"Missing render ABI");
        gpu=static_cast<const NorthStarRenderApi*>(mod->api);
        require(gpu->create&&gpu->destroy&&gpu->draw&&gpu->set_sky,
                "Missing sky functions");
        const auto ext=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_CAPTURE_MODULE_ABI);
        const auto* capture=ext?
            static_cast<const NorthStarRenderCaptureApi*>(ext->api):nullptr;
        const auto sky_extension=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_SKY_MODULE_ABI);
        const auto* sky_gpu=sky_extension?
            static_cast<const NorthStarRenderSkyApi*>(sky_extension->api):nullptr;
        const auto frame_ext=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_SKY_FRAME_MODULE_ABI);
        const auto* sky_frame=frame_ext?
            static_cast<const NorthStarRenderSkyFrameApi*>(frame_ext->api):nullptr;
        const auto layers_ext=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,
            NORTHSTARCPP_RENDER_SKY_LAYERS_MODULE_ABI);
        const auto* sky_layers=layers_ext?
            static_cast<const NorthStarRenderSkyLayersApi*>(layers_ext->api):nullptr;
        if(cloud_layer_test)
            require(sky_layers &&
                    sky_layers->abi_version==NORTHSTARCPP_RENDER_SKY_LAYERS_ABI &&
                    sky_layers->struct_size>=sizeof(NorthStarRenderSkyLayersApi) &&
                    sky_layers->set_layers &&
                    gpu_uniform_test,
                    "Sky layers ABI or GPU uniforms unavailable");
        if(gpu_uniform_test) {
            require(sky_gpu && sky_gpu->abi_version==NORTHSTARCPP_RENDER_SKY_ABI &&
                    sky_gpu->set_uniforms,"GPU Sky uniform ABI not available");
            require(sky_frame && sky_frame->abi_version==NORTHSTARCPP_RENDER_SKY_FRAME_ABI &&
                    sky_frame->struct_size>=sizeof(NorthStarRenderSkyFrameApi) &&
                    sky_frame->set_frame,"GPU Sky frame extension not available");
        }
        WNDCLASSW wc{};
        wc.lpfnWndProc=DefWindowProcW;
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=cls;
        registered=RegisterClassW(&wc)!=0;
        require(registered,"Cannot register window");
        window=CreateWindowW(cls,L"Sky Shader GPU QA",WS_OVERLAPPEDWINDOW,
            100,100,400,300,nullptr,nullptr,wc.hInstance,nullptr);
        require(window!=nullptr,"Cannot create GPU window");
        ShowWindow(window,SW_SHOW);
        if(world_cloud_shadows) {
            SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_SHADOWS","0");
            SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_CSM","0");
            SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_DEFERRED","1");
            SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HDR","0");
            SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_HDR","0");
        }
        ctx=gpu->create(window,warp?1u:0u);
        if(!ctx)throw std::runtime_error(std::string("Cannot create renderer: ")+
            (mod->last_error?mod->last_error():"unknown"));
        if(world_cloud_shadows) {
            require(capture && sky_gpu && sky_layers,"Missing weather framebuffer test APIs");
            check_world_cloud_shadows(query,*gpu,ctx,*capture,*sky_gpu,*sky_layers);
            cleanup();
            return 0;
        }
        NorthStarSkyVertex vertices[]{
            {-6,-6,2,0,0},{6,-6,2,1,0},
            {6,6,2,1,1},{-6,6,2,0,1}};
        std::uint32_t indices[]{0,1,2,0,2,3};
        NorthStarRenderFrame frame{};
        frame.selected=-1;
        // Explicit first-person camera: sky rays on both backends must match
        // the camera's yaw/pitch instead of D3D12 third-person focus orbit.
        frame.first_person=1u;
        frame.camera_fov_y_degrees=70.f;
        frame.camera_near_clip=.1f;
        frame.camera_far_clip=250.f;
        // Vulkan has no public capture ABI: at least require its internal
        // verify_pixels GPU-readback path for each sky update.
        frame.verify_pixels=capture?0u:1u;
        northstarcpp::SkyEnvironment env;
        northstarcpp::SkySettings config{};
        config.enabled=true;config.sun=true;
        config.moon=false;config.stars=false;config.clouds=true;
        config.time_of_day=12.;config.cloud_coverage=.3;
        config.cloud_speed=.12;config.day_length_seconds=86400;
        // Equinox at equator: 18:00 is a genuine solar sunset;
        // at northern summer 18:00 can still be full daylight.
        config.latitude_degrees=0.;config.day_of_year=81;
        env.configure(config);
        unsigned texture_uploads=0;
        // Use the production GPU source atlas for uniform-only testing.
        // CPU-composited colored sky is legacy fallback, NOT cloud weather.
        auto source_texture=gpu_uniform_test?
            northstarcpp::SkyEnvironment::render_gpu_cloud_rgba(128,64):
            env.render_rgba(128,64);
        if(gpu_uniform_test) {
            NorthStarGpuSkyUniforms invalid{};
            invalid.cloud[0]=1.5f;
            require(!sky_gpu->set_uniforms(ctx,&invalid),
                    "GPU Sky accepted invalid cloud coverage");
            const NorthStarGpuSkyUniforms valid{};
            const NorthStarGpuCelestialUniforms invalid_celestial{0.f,1.f,0.f,1.5f};
            require(!sky_frame->set_frame(ctx,&valid,&invalid_celestial),
                    "GPU Sky accepted invalid star density");
        }
        // Fixed local weather is injected only by the cloud-layer raster
        // regressions below. Sun, atmosphere, atlas and world time stay fixed.
        bool spatial_cloud_fixture=false;
        bool suppress_lightning_flash=false;
        auto submit_uniform=[&] {
            const auto snapshot=env.snapshot();
            NorthStarGpuSkyUniforms uniform{};
            uniform.sun_direction[0]=snapshot.sun_direction.x;
            uniform.sun_direction[1]=snapshot.sun_direction.y;
            uniform.sun_direction[2]=snapshot.sun_direction.z;
            uniform.sun_direction[3]=float(snapshot.settings.fog_density);
            uniform.moon_direction[0]=snapshot.moon_direction.x;
            uniform.moon_direction[1]=snapshot.moon_direction.y;
            uniform.moon_direction[2]=snapshot.moon_direction.z;
            uniform.moon_direction[3]=suppress_lightning_flash?0.f:float(snapshot.lightning_flash);
            uniform.camera_world[3]=float(snapshot.convective_clouds);
            uniform.atmosphere[0]=float(snapshot.daylight);
            uniform.atmosphere[1]=float(snapshot.settings.haze);
            uniform.atmosphere[2]=float(snapshot.settings.sun_intensity);
            uniform.atmosphere[3]=float(snapshot.settings.moon_intensity);
            uniform.cloud[0]=float(snapshot.settings.cloud_coverage);
            uniform.cloud[1]=float(snapshot.settings.cloud_speed);
            uniform.cloud[2]=float(snapshot.flow_phase);
            uniform.cloud[3]=float(snapshot.moon_illumination);
            uniform.wind_world[0]=float(snapshot.wind_offset_x_m*.001);
            uniform.wind_world[1]=float(snapshot.wind_offset_z_m*.001);
            uniform.wind_world[2]=float(snapshot.wind.speed_mps);
            uniform.wind_world[3]=float(snapshot.wind.gust_multiplier);
            uniform.flags[0]=snapshot.settings.enabled?1.f:0.f;
            uniform.flags[1]=snapshot.settings.sun?1.f:0.f;
            uniform.flags[2]=snapshot.settings.moon?1.f:0.f;
            uniform.flags[3]=snapshot.settings.clouds?1.f:0.f;
            if(spatial_cloud_fixture) {
                uniform.spatial_meta[0]=1.f;
                uniform.spatial_meta[2]=0.f;
                uniform.spatial_meta[3]=0.f;
                // A stationary, broad storm cell covers the visible cloud
                // rays. No rain or lightning can change the comparison.
                uniform.spatial_geometry[0][2]=.01f;
                uniform.spatial_geometry[0][3]=.01f;
                uniform.spatial_weather[0][0]=1.f;
                uniform.spatial_weather[0][1]=.8f;
                uniform.spatial_weather[0][3]=1.f;
            }
            const double latitude=snapshot.settings.latitude_degrees*.017453292519943295;
            const NorthStarGpuCelestialUniforms celestial{float(std::sin(latitude)),
                float(std::cos(latitude)),float(snapshot.sidereal_angle),
                snapshot.settings.stars?float(snapshot.settings.star_density):0.f};
            require(sky_frame->set_frame(ctx,&uniform,&celestial)!=0,
                    "Sky GPU uniform update failed");
        };
        unsigned frame_dump_index=0;
        std::uint32_t captured_width=0,captured_height=0;
        auto draw=[&](const char* label) {
            auto rgba=env.render_rgba(128,64);
            std::uint64_t srcsum=0;
            for(auto const c:rgba)srcsum+=c;
            std::printf("CPU %s source_checksum=%llu time=%.3f flow=%.3f\n",
                label,(unsigned long long)srcsum,env.snapshot().settings.time_of_day,
                env.snapshot().flow_phase);
            auto* atlas=gpu_uniform_test?source_texture.data():rgba.data();
            NorthStarSky sky{vertices,4,indices,6,atlas,128,64,1,1,1};
            if(!gpu_uniform_test || texture_uploads==0) {
                if(!gpu->set_sky(ctx,&sky))
                    throw std::runtime_error(std::string("set_sky ")+label+": "+
                        (mod->last_error?mod->last_error():"unknown"));
                ++texture_uploads;
            }
            if(gpu_uniform_test)submit_uniform();
            // Explicitly warm the provider's swapchain and update queue,
            // then capture the latest frame, not the previous in-flight one.
            for(int pass=0;pass<4;++pass) {
                if(pass==3 && capture)
                    require(capture->request(ctx)!=0,"Capture request failed");
                if(!gpu->draw(ctx,&frame))
                    throw std::runtime_error(std::string("draw ")+label+": "+
                        (mod->last_error?mod->last_error():"unknown"));
            }
            std::vector<std::uint8_t> result;
            if(capture) {
                std::uint32_t width=0,height=0;
                // Vulkan Capture ABI is non-blocking: poll the submitted
                // fence instead of invoking vkQueueWaitIdle or a CPU wait.
                bool ready=false;
                for(int retry=0;retry<1500;++retry) {
                    if(capture->read(ctx,nullptr,0,&width,&height)) {
                        ready=true;break;
                    }
                    Sleep(1);
                }
                require(ready,"GPU async readback did not complete");
                require(width>50&&height>50&&width<=4096&&height<=4096,
                        "Invalid readback dimensions");
                result.resize(std::size_t(width)*height*4);
                require(capture->read(ctx,result.data(),
                    std::uint32_t(result.size()),&width,&height)!=0,
                    "GPU pixel copy failed");
                captured_width=width;
                captured_height=height;
                std::uint64_t sum=0;
                for(std::size_t i=0;i<result.size();i+=4)
                    sum+=result[i]+result[i+1]+result[i+2];
                std::printf("GPU %s frame %ux%u bytes=%zu rgb_checksum=%llu first=%u,%u,%u\n",
                    label,width,height,result.size(),(unsigned long long)sum,
                    result[0],result[1],result[2]);
                if(save_sky) {
                    std::filesystem::path const directory="out/qa/sky_frames";
                    std::filesystem::create_directories(directory);
                    std::string safe_label(label);
                    for(char& c:safe_label)
                        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
                             (c>='0'&&c<='9')||c=='-'))c='_';
                    auto const name=std::string(mod->provider)+"_"+
                        std::to_string(frame_dump_index++)+"_"+safe_label+".ppm";
                    std::ofstream stream(directory/name,std::ios::binary);
                    require(stream.good(),"Cannot write GPU sky capture");
                    stream<<"P6\n"<<width<<" "<<height<<"\n255\n";
                    for(std::size_t i=0;i<result.size();i+=4)
                        stream.write(reinterpret_cast<char const*>(&result[i]),3);
                    require(stream.good(),"Truncated sky capture PPM");
                    std::printf("SKY_CAPTURE %s\n",(directory/name).string().c_str());
                }
            }
            return result;
        };
        auto noon=draw("noon");
        config.cloud_coverage=.96;env.configure(config);
        auto noon_overcast=draw("noon-cloud-coverage");
        config.cloud_coverage=.30;
        config.time_of_day=18.;env.configure(config);
        auto sunset=draw("sunset");
        config.cloud_coverage=.96;env.configure(config);
        auto overcast=draw("overcast");
        // Verify 5 seconds of advection in daylight with the Sun fixed.
        // Clock movement must not satisfy the cloud-motion assertion.
        env.set_time(12.);
        auto flow_start=draw("flow-start");
        for(int i=0;i<5;++i)env.advance(1.);
        env.set_time(12.);
        auto moved=draw("flow+5sec");
        if(gpu_uniform_test) {
            // Advance across phase 1.0: shader wind is continuous and the
            // static cloud weather atlas must not be re-uploaded.
            for(int i=0;i<6;++i)env.advance(1.);
            env.set_time(12.);
            auto after_wrap=draw("flow+11sec-no-reset");
            if(capture)
                require(changed(moved,after_wrap)>20u,
                        "Cloud wind stopped after the 0..1 atlas wrap");
        }
        env.set_time(config.time_of_day);
        if(gpu_uniform_test && capture) {
            // Translation of the actual camera must change world-space
            // clouds while the sun and weather uniforms are held constant.
            frame.camera_x=0.f;
            auto before_movement=draw("camera-translation-start");
            frame.camera_x=4500.f;
            auto after_movement=draw("camera-translation-world-4500m");
            auto const translated=changed(before_movement,after_movement);
            std::printf("GPU sky world_anchor changed_pixels=%llu\n",
                (unsigned long long)translated);
            require(translated>200u,
                    "Cloud density incorrectly follows the camera");
            frame.camera_x=0.f;
        }

        if(gpu_uniform_test && capture) {
            // The same immutable GPU weather atlas must render clear and
            // convective storm clouds. Storm lightning must reach GPU uniforms.
            env.set_weather_preset("clear",0.);
            auto clear_weather=draw("weather-profile-clear");
            env.set_weather_preset("storm",0.);
            auto storm_weather=draw("weather-profile-storm");
            require(changed(clear_weather,storm_weather)>800u,
                    "Storm cloud morphology/coverage did not change on GPU");
            // Resolve the bright primary stroke instead of accidentally
            // selecting a dim tail with 250 ms sampling. Search at most
            // 20 simulation seconds without drawing every integration step.
            double sampled_flash=0.;
            for(int i=0;i<2400;++i) {
                env.advance(1./120.);
                sampled_flash=env.snapshot().lightning_flash;
                if(sampled_flash>=.85)break;
            }
            require(sampled_flash>=.85,
                    "Storm lighting envelope did not reach a resolved bright stroke");
            // Hold the resolved world state fixed. The two captures differ
            // only in the submitted lightning intensity, so wind or a later
            // solar position cannot satisfy the lighting assertion.
            suppress_lightning_flash=true;
            auto no_lightning=draw("weather-storm-flash-suppressed");
            suppress_lightning_flash=false;
            auto lightning=draw("weather-storm-flash");
            const auto flash_pixels=changed(no_lightning,lightning);
            std::printf("CLOUD_LIGHTNING_GPU %s flash=%.6f changed_pixels=%llu\n",
                mod->provider,sampled_flash,static_cast<unsigned long long>(flash_pixels));
            require(flash_pixels>150u,
                    "Storm sky failed to respond to an isolated lightning pulse");
            require(texture_uploads==1,
                    "Weather profile updated GPU texture instead of uniforms");
            env.clear_weather_preset(0.);
        }
        if(save_sky && capture) {
            // A short repeatable camera-motion trace with real overcast
            // clouds; the old view sweep disables clouds deliberately.
            config.time_of_day=12.;
            config.clouds=true;
            config.cloud_coverage=.75;
            config.haze=.45;
            env.configure(config);
            for(int k=0;k<12;++k) {
                frame.camera_yaw=float(k)*.004f;
                frame.camera_x=float(k)*.12f;
                auto name=std::string("cloud-motion-")+std::to_string(k);
                draw(name.c_str());
            }
            frame.camera_x=0.f;
            frame.camera_yaw=0.f;
        }
        if(view_sweep) {
            require(gpu_uniform_test && capture,
                    "Camera sweep requires GPU sky and pixel readback");
            config.time_of_day=12.;
            config.clouds=false;
            config.cloud_coverage=0.;
            env.configure(config);
            constexpr float pi=3.14159265358979323846f;
            std::uint64_t min_covered=UINT64_MAX;
            for(int pitch_step=-2;pitch_step<=2;++pitch_step) {
                for(int yaw_step=0;yaw_step<8;++yaw_step) {
                    frame.camera_yaw=float(yaw_step)*(pi/4.f);
                    frame.camera_pitch=float(pitch_step)*.28f;
                    auto image=draw("camera-sweep");
                    std::uint64_t covered=0,ultra_dark=0;
                    std::uint64_t rgb_sum=0;
                    for(std::size_t j=0;j<image.size();j+=4) {
                        auto brightness=unsigned(image[j])+
                                        unsigned(image[j+1])+unsigned(image[j+2]);
                        rgb_sum+=brightness;
                        if(brightness>82) ++covered;
                        if(brightness<35) ++ultra_dark;
                    }
                    const auto total=image.size()/4;
                    min_covered=std::min(min_covered,covered);
                    if(covered<total*95/100) {
                        std::fprintf(stderr,
                            "Sky frustum gap yaw=%d pitch=%d pixels=%llu/%llu "
                            "ultra_dark=%llu mean_rgb=%.1f\n",
                            yaw_step,pitch_step,
                            (unsigned long long)covered,
                            (unsigned long long)total,
                            (unsigned long long)ultra_dark,
                            double(rgb_sum)/double(total));
                        throw std::runtime_error("Sky frustum coverage incomplete");
                    }
                }
            }
            std::printf("PASS: 40 camera orientations, minimum colored sky=%llu/100224\n",
                (unsigned long long)min_covered);
            frame.camera_yaw=frame.camera_pitch=0.f;
        }
        if(volume_sweep) {
            require(gpu_uniform_test && capture,
                    "Volume sweep requires uniform GPU sky and capture ABI");
            // One immutable weather volume and three camera positions.
            // Exact same world clock and atlas; only observer and uniforms vary.
            northstarcpp::SkyEnvironmentVolume region{};
            region.id="gpu_qa_fog";
            region.shape=northstarcpp::SkyVolumeShape::Box;
            region.kind=northstarcpp::SkyVolumeKind::Weather;
            region.center={0,0,0};
            region.half_extents={10,30,10};
            region.fade_distance=10.;
            region.priority=30;
            region.strength=1.;
            region.values={.sun_intensity=.15,.moon_intensity=.1,
                .cloud_coverage=.95,.fog_density=.15,
                .haze=.88,.star_density=.08};
            env.configure(config);
            env.configure_volumes({region});
            env.set_observer({35,0,0});
            auto const outside=draw("volume-outside");
            env.set_observer({10,0,0});
            auto const boundary=draw("volume-boundary");
            env.set_observer({0,0,0});
            auto const inside=draw("volume-inside");
            const auto edge_pixels=changed(outside,boundary);
            const auto center_pixels=changed(outside,inside);
            std::printf("GPU volume sweep boundary_changed=%llu inside_changed=%llu\n",
                (unsigned long long)edge_pixels,(unsigned long long)center_pixels);
            require(edge_pixels>300 && center_pixels>1000,
                    "Environment volume does not affect GPU sky pixels");
            require(texture_uploads==1,
                    "Environment volumes must update GPU uniforms, not re-upload atlas");
            env.clear_volumes();
        }
        if(cloud_layer_test) {
            require(capture!=nullptr,
                    "Cloud layer GPU QA requires frame capture ABI");
            // Verify three independently authored cloud bands reach actual
            // graphics shaders, not only a CPU-owned or cached UBO.
            config.time_of_day=12.;
            config.clouds=true;
            config.cloud_coverage=.9;
            env.configure(config);
            env.clear_weather_preset(0.);
            const auto legacy=draw("cloud-bands-legacy");
            NorthStarGpuCloudLayers bands{};
            const float geometry[3][4]{
                {1.15f,5.40f,1.f,3.f},
                {7.2f,11.0f,1.f,3.f},
                {3.1f,6.3f,1.f,3.f}
            };
            const float dynamics[3][4]{
                {1.6f,.8f,1.4f,1.f},
                {1.2f,.7f,1.4f,1.f},
                {.9f,.45f,1.2f,1.f}
            };
            std::memcpy(bands.geometry,geometry,sizeof geometry);
            std::memcpy(bands.dynamics,dynamics,sizeof dynamics);
            require(sky_layers->set_layers(ctx,&bands)!=0,
                    "Cannot submit authored GPU cloud bands");
            const auto authored=draw("cloud-bands-authored");
            auto pixels=changed(legacy,authored);
            std::printf("CLOUD_LAYERS_GPU %s changed_pixels=%llu\n",
                mod->provider,(unsigned long long)pixels);
            require(pixels>160u,
                    "Authored cloud bands did not change real GPU pixels");

            // Keep the world coverage, sun, atmosphere and atlas fixed.
            // Only the low band's occupied fraction changes on the GPU.
            auto low=bands;
            low.dynamics[1][3]=low.dynamics[2][3]=0.f;
            low.geometry[0][3]=1.f;
            auto draw_coverage=[&](float coverage,const char* label) {
                low.geometry[0][2]=coverage;
                require(sky_layers->set_layers(ctx,&low),"Cannot submit low cloud coverage");
                return draw(label);
            };
            const auto clear_low=draw_coverage(0.f,"low-clear");
            const auto scattered_low=draw_coverage(.34f,"low-scattered");
            const auto overcast_low=draw_coverage(.94f,"low-overcast");
            const auto scattered_pixels=changed(clear_low,scattered_low);
            const auto overcast_pixels=changed(clear_low,overcast_low);
            std::printf("CLOUD_COVERAGE_GPU %s scattered=%llu overcast=%llu\n",
                mod->provider,static_cast<unsigned long long>(scattered_pixels),
                static_cast<unsigned long long>(overcast_pixels));
            require(scattered_pixels>100u && overcast_pixels>scattered_pixels,
                    "Higher coverage did not occupy more pixels with light and density fixed");

            // Centre the camera on the same Sun below and above the deck.
            // Atmosphere, solar intensity and the atlas stay fixed.
            const auto cloud_frame=frame;
            env.set_time(14.);
            const auto sun=env.snapshot().sun_direction;
            frame.camera_override=1;
            frame.camera_y=0.f;
            frame.camera_pitch=std::asin(sun.y);
            frame.camera_yaw=std::atan2(sun.x,sun.z);
            frame.camera_fov_y_degrees=12.f;
            auto centre_light=[&](std::vector<std::uint8_t> const& pixels) {
                unsigned sum=0;
                for(int y=-2;y<=2;++y)for(int x=-2;x<=2;++x) {
                    const auto i=(std::size_t(int(captured_height/2)+y)*captured_width+
                        (int(captured_width/2)+x))*4;
                    sum+=pixels[i]+pixels[i+1]+pixels[i+2];
                }
                return sum/25u;
            };
            const auto sun_clear=centre_light(draw_coverage(0.f,"sun-clear"));
            low.geometry[0][3]=4.f;
            const auto sun_hidden=centre_light(draw_coverage(1.f,"sun-behind-cloud"));
            frame.camera_y=6000.f;
            const auto sun_above=centre_light(draw("sun-above-cloud"));
            std::printf("CLOUD_SUN_GPU %s clear=%u behind=%u above=%u\n",
                mod->provider,sun_clear,sun_hidden,sun_above);
            require(sun_clear>sun_hidden+90u && sun_above>sun_hidden+90u,
                    "Cloud volume did not occlude the solar disc along the view ray");
            frame=cloud_frame;
            env.set_time(config.time_of_day);

            bands.geometry[0][0]=2.6f;
            bands.geometry[0][1]=3.4f;
            bands.dynamics[0][0]=-2.4f;
            require(sky_layers->set_layers(ctx,&bands)!=0,
                    "Cannot modify authored cloud altitude/wind");
            const auto modified=draw("cloud-bands-updated");
            require(changed(authored,modified)>70u,
                    "Cloud altitude/wind changes did not reach GPU rasterization");
            NorthStarGpuCloudLayers invalid=bands;
            invalid.geometry[0][1]=invalid.geometry[0][0];
            require(!sky_layers->set_layers(ctx,&invalid),
                    "Cloud provider accepted invalid altitude interval");
            require(sky_layers->set_layers(ctx,nullptr)!=0,
                    "Cannot clear authored cloud bands");
            auto restored=draw("cloud-bands-legacy-restored");
            require(changed(legacy,restored)<25u,
                    "Clearing cloud profile did not restore legacy GPU scene");

            config.cloud_speed=1.;
            config.wind_heading_degrees=0.;
            config.wind_gustiness=0.;
            env.configure(config);
            for(int i=0;i<140;++i)env.advance(1.);
            env.set_time(12.);
            env.set_weather_preset("storm",0.);
            const char* band_labels[]={"low","cirrus","anvil"};
            for(unsigned band=0;band<3;++band) {
                for(unsigned i=0;i<3;++i)bands.dynamics[i][3]=(i==band)?1.f:0.f;
                // Opposite vectors of identical length must move the pattern
                // to different places even when every other uniform is fixed.
                bands.dynamics[band][0]=0.f;
                bands.dynamics[band][1]=2.5f;
                require(sky_layers->set_layers(ctx,&bands)!=0,
                        "Cannot submit rightward cloud wind");
                const auto right=draw((std::string(band_labels[band])+"-wind-right").c_str());
                bands.dynamics[band][1]=-2.5f;
                require(sky_layers->set_layers(ctx,&bands)!=0,
                        "Cannot submit leftward cloud wind");
                const auto left=draw((std::string(band_labels[band])+"-wind-left").c_str());
                const auto directional=changed(right,left);
                std::printf("CLOUD_WIND_GPU %s %s changed_pixels=%llu\n",mod->provider,
                    band_labels[band],(unsigned long long)directional);
                require(directional>70u,"Opposite band wind vectors rendered the same cloud field");
            }
            env.clear_weather_preset(0.);
            require(sky_layers->set_layers(ctx,nullptr)!=0,"Cannot clear wind test profile");

            config.moon_phase=.5;
            config.moon_intensity=1.5;
            config.moon=false;
            config.time_of_day=0.;
            env.configure(config);
            const auto unlit=draw("clouds-moon-disabled");
            config.moon=true;
            env.configure(config);
            const auto moonlit=draw("clouds-under-full-moon");
            require(changed(unlit,moonlit)>150u,
                    "Full moon did not illuminate the night cloud field");

            // At noon, isolate the cirrus sheet and look from both sides.
            config.time_of_day=12.;
            env.configure(config);
            frame.camera_override=1;
            frame.camera_y=11000.f;
            frame.camera_pitch=-.55f;
            bands.dynamics[0][3]=bands.dynamics[1][3]=bands.dynamics[2][3]=0.f;
            require(sky_layers->set_layers(ctx,&bands),"Cannot disable cloud decks");
            const auto clear_above=draw("above-cirrus-disabled");
            bands.dynamics[1][3]=1.f;
            require(sky_layers->set_layers(ctx,&bands),"Cannot enable isolated cirrus");
            const auto above_pixels=changed(clear_above,draw("above-cirrus-enabled"));
            frame.camera_y=0.f;
            frame.camera_pitch=.55f;
            const auto below=draw("below-cirrus-enabled");
            bands.dynamics[1][3]=0.f;
            require(sky_layers->set_layers(ctx,&bands),"Cannot disable isolated cirrus");
            const auto below_pixels=changed(below,draw("below-cirrus-disabled"));
            std::printf("CIRRUS_GPU %s above=%llu below=%llu\n",mod->provider,
                (unsigned long long)above_pixels,(unsigned long long)below_pixels);
            require(above_pixels>150u && below_pixels>150u,
                    "Cirrus was not visible from both sides");

            // Spatial weather controls coverage only for enabled bands.
            // Compare actual framebuffer pixels with precisely the same
            // atlas, lighting, camera and clock on each side of the toggle.
            const auto spatial_config=config;
            const auto spatial_frame=frame;
            const auto spatial_bands=bands;
            config.cloud_coverage=0.;
            config.moon=false;
            env.configure(config);
            frame.camera_override=1;
            frame.camera_x=frame.camera_z=0.f;
            frame.camera_y=10.f;
            frame.camera_pitch=.65f;
            frame.camera_yaw=.4f;
            frame.camera_fov_y_degrees=70.f;
            for(unsigned band=0;band<3;++band)bands.dynamics[band][3]=0.f;
            bands.geometry[1][2]=0.f;
            bands.geometry[1][3]=2.f;
            require(sky_layers->set_layers(ctx,&bands),
                    "Cannot submit disabled spatial-weather cloud bands");
            const auto disabled_without_cell=draw("spatial-cloud-bands-disabled-clear");
            spatial_cloud_fixture=true;
            const auto disabled_with_cell=draw("spatial-cloud-bands-disabled-storm");
            const auto disabled_delta=changed(disabled_without_cell,disabled_with_cell);
            require(disabled_delta<25u,
                    "Spatial weather re-enabled an explicitly disabled cloud band");

            // Remove cirrus optical density as well as its enable flag, so
            // the old cirrus resurrection bug cannot make this low-band
            // regression pass accidentally. Background coverage remains zero.
            bands.geometry[1][3]=0.f;
            bands.geometry[0][0]=1.2f;
            bands.geometry[0][1]=4.8f;
            bands.geometry[0][2]=0.f;
            bands.geometry[0][3]=2.8f;
            bands.dynamics[0][0]=1.f;
            bands.dynamics[0][1]=0.f;
            bands.dynamics[0][3]=1.f;
            require(sky_layers->set_layers(ctx,&bands),
                    "Cannot submit an enabled band with zero background coverage");
            spatial_cloud_fixture=false;
            const auto empty_background=draw("spatial-low-band-clear-background");
            spatial_cloud_fixture=true;
            const auto local_storm=draw("spatial-low-band-local-storm");
            const auto local_storm_pixels=changed(empty_background,local_storm);
            std::printf("CLOUD_SPATIAL_GPU %s disabled_delta=%llu local_storm=%llu\n",
                mod->provider,static_cast<unsigned long long>(disabled_delta),
                static_cast<unsigned long long>(local_storm_pixels));
            require(local_storm_pixels>400u,
                    "Local weather could not populate an enabled zero-background cloud band");
            spatial_cloud_fixture=false;
            config=spatial_config;
            env.configure(config);
            frame=spatial_frame;
            bands=spatial_bands;
            require(sky_layers->set_layers(ctx,&bands),
                    "Cannot restore cloud profile after spatial-weather regression");
            require(sky_layers->set_layers(ctx,nullptr),"Cannot restore default cloud layers");
            frame.camera_override=0;
            frame.camera_pitch=0.f;
        }
        if(gpu_uniform_test && capture) {
            config.moon=false;
            config.clouds=false;
            config.stars=false;
            config.haze=.1;
            config.time_of_day=0.;
            env.configure(config);
            frame.camera_override=1;
            frame.camera_y=5.f;
            frame.camera_pitch=.85f;
            const auto empty_night=draw("stars-disabled");
            config.stars=true;
            config.star_density=1.;
            env.configure(config);
            const auto stars=draw("stars-midnight");
            env.set_time(2.25);
            const auto rotated=draw("stars-after-rotation");
            const auto new_pixels=changed(empty_night,stars);
            const auto moved_pixels=changed(stars,rotated);
            std::printf("CELESTIAL_GPU %s visible=%llu rotated=%llu\n",mod->provider,
                (unsigned long long)new_pixels,(unsigned long long)moved_pixels);
            require(new_pixels>65u && moved_pixels>65u,
                    "GPU star visibility or sidereal rotation is missing");
            config.time_of_day=12.;
            env.configure(config);
            const auto daylight_stars=draw("stars-day-enabled");
            config.stars=false;
            env.configure(config);
            require(changed(daylight_stars,draw("stars-day-disabled"))<10u,
                    "Stars stayed visible in daylight");
            frame.camera_override=0;
            frame.camera_pitch=0.f;
        }
        if(gpu_uniform_test) {
            // 60 consecutive production-style GPU frames: simulation advances
            // smoothly, but no new texture or sky geometry is submitted.
            for(int i=0;i<60;++i) {
                env.set_time(12.+6.*double(i)/59.);
                env.advance(1./60.);
                submit_uniform();
                require(gpu->draw(ctx,&frame)!=0,
                        "Continuous GPU Sky frame submission failed");
            }
            require(texture_uploads==1,
                    "Continuous Sky timeline unexpectedly uploaded a texture");
        }
        if(gpu_uniform_test) {
            require(texture_uploads==1,
                    "GPU Sky must keep one stable texture across all updates");
            std::printf("SKY_GPU_UNIFORMS texture_uploads=%u "
                        "uniform_updates=4\n",texture_uploads);
        }
        require(gpu->set_sky(ctx,nullptr)!=0,"Cannot clear GPU sky");
        require(gpu->draw(ctx,&frame)!=0,"Cannot draw after sky reset");
        if(capture){
            auto t=changed(noon,sunset),c=changed(sunset,overcast),
                m=changed(flow_start,moved);
            auto noon_clouds=changed(noon,noon_overcast);
            std::printf("GPU sky changed_pixels: sun=%llu coverage=%llu "
                        "noon_clouds=%llu flow=%llu\n",
                        (unsigned long long)t,(unsigned long long)c,
                        (unsigned long long)noon_clouds,(unsigned long long)m);
            require(t>100,"Sun/time sky change absent on GPU");
            require(c>100,"Cloud coverage change absent on GPU");
            require(m>20,"Animated clouds change absent on GPU");
            std::printf("PASS: %s GPU real frame sky changed over time\n",mod->provider);
        }else {
            std::printf("PARTIAL: %s renders/reuploads sky, no GPU capture "
                        "extension to confirm pixel motion\n",mod->provider);
        }
        cleanup();return 0;
    }catch(std::exception const& e){
        std::fprintf(stderr,"FAIL sky GPU: %s\n",e.what());
        cleanup();return 1;
    }
}
