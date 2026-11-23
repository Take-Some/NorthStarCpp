#include "viewport.hpp"
#include <northstarcpp/camera.hpp>
#include <northstarcpp/material_ymat_authoring.hpp>
#include <northstarcpp/sky_environment.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <windows.h>

namespace {
using namespace northstarcpp;
namespace fs=std::filesystem;

void require(bool condition,char const* message) {
    if(!condition)throw std::runtime_error(message);
}

struct Fixture {
    fs::path root=fs::temp_directory_path()/
        ("northstar-foliage-"+std::to_string(GetCurrentProcessId()));

    ~Fixture() {
        std::error_code error;
        fs::remove_all(root,error);
    }

    void write() const {
        fs::create_directories(root/"assets");
        fs::create_directories(root/"sharedAssets");
        std::ofstream mesh(root/"assets/plant.obj");
        for(float height:{0.f,.36f,.72f,1.2f,1.8f,2.4f}) {
            mesh<<"v -.3 "<<height<<" 0\nv .3 "<<height<<" 0\n";
        }
        mesh<<"vn 0 0 -1\n";
        for(unsigned row=0;row<5;++row) {
            const unsigned a=row*2+1,b=a+1,c=a+2,d=a+3;
            mesh<<"f "<<a<<"//1 "<<d<<"//1 "<<b<<"//1\n"
                <<"f "<<a<<"//1 "<<c<<"//1 "<<d<<"//1\n";
        }
        require(mesh.good(),"Cannot save foliage mesh");
        auto const authored=shared_assets::encode_editor_ymat(
            R"({"schema":1,"name":"Green","shader":"unlit","base_color":"#35d83c",
                "metallic":0,"roughness":1,"foliage_wind":[1,0,1.8,0.15]})");
        auto const bytes=shared_assets::encode_editor_ymat(shared_assets::decode_editor_ymat(authored));
        std::ofstream foliage(root/"assets/foliage.ymat",std::ios::binary);
        foliage.write(reinterpret_cast<char const*>(bytes.data()),bytes.size());
        require(foliage.good(),"Cannot save foliage material");
        std::ofstream rigid(root/"assets/rigid.material-instance.json");
        rigid<<R"({"schema":1,"parent":"foliage.ymat","overrides":{"foliage_wind":[0,0,1.8,0.15]}})";
        require(rigid.good(),"Cannot save rigid control material");
    }
};

std::size_t changed(Viewport::CapturedFrame const& a,Viewport::CapturedFrame const& b,
                    unsigned x0,unsigned x1,unsigned y0,unsigned y1) {
    require(a.width==b.width && a.height==b.height,"Capture dimensions changed");
    std::size_t count=0;
    for(unsigned y=y0;y<y1;++y)for(unsigned x=x0;x<x1;++x) {
        const auto i=(std::size_t(y)*a.width+x)*4u;
        const auto delta=std::abs(int(a.rgba[i+1])-int(b.rgba[i+1]));
        if(delta>25)++count;
    }
    return count;
}

std::size_t green_pixels(Viewport::CapturedFrame const& frame,unsigned x0,unsigned x1) {
    std::size_t count=0;
    for(unsigned y=0;y<frame.height;++y)for(unsigned x=x0;x<x1;++x) {
        const auto i=(std::size_t(y)*frame.width+x)*4u;
        count+=frame.rgba[i+1]>80 && frame.rgba[i+1]>frame.rgba[i]+25 &&
            frame.rgba[i+1]>frame.rgba[i+2]+25;
    }
    return count;
}

Scene fixture_scene() {
    Scene scene;
    scene.version=3;
    scene.name="Wind fixture";
    for(unsigned i=0;i<2;++i) {
        SceneObject plant;
        plant.name=i?"Rigid control":"Foliage";
        plant.node.id=i+1;
        plant.node.asset="plant.obj";
        plant.node.collision=false;
        plant.position={i?2.7f:-2.7f,0.f,6.f};
        scene.components.push_back({plant.node.id,"northstarcpp.editor.material",1,
            i?"rigid.material-instance.json":"foliage.ymat"});
        scene.objects.push_back(std::move(plant));
    }
    return scene;
}
}

int main(int argc,char** argv) {
    if(argc!=2)return 2;
    SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HDR","0");
    SetEnvironmentVariableA("NORTHSTARCPP_ENABLE_VULKAN_HDR","0");
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW window_class{};
    window_class.lpfnWndProc=DefWindowProcW;
    window_class.hInstance=instance;
    window_class.lpszClassName=L"NorthStarFoliageWindSmoke";
    if(!RegisterClassW(&window_class))return 2;
    const auto hwnd=CreateWindowW(window_class.lpszClassName,
        L"NorthStar foliage wind GPU test",WS_OVERLAPPEDWINDOW,30,30,700,480,
        nullptr,nullptr,instance,nullptr);
    if(!hwnd) {
        UnregisterClassW(window_class.lpszClassName,instance);
        return 2;
    }
    ShowWindow(hwnd,SW_SHOW);
    int status=0;
    try {
        Fixture files;
        files.write();
        Viewport viewport(hwnd,false);
        require(viewport.renderer_provider_name().find(argv[1])!=std::string::npos,
            "Unexpected renderer for foliage QA");
        viewport.set_asset_sources(files.root,{},{},files.root/"sharedAssets");
        viewport.set_preview_static_cache(true);
        const auto scene=fixture_scene();
        CameraPose camera;
        camera.position={0.f,1.2f,0.f};
        camera.fov_y_degrees=55.f;
        auto draw=[&] {viewport.draw(scene,-1,false,nullptr,nullptr,false,&camera,nullptr,false);};
        auto capture=[&] {
            draw();
            require(viewport.request_scene_frame_capture(),"Cannot request foliage frame");
            draw();
            for(unsigned i=0;i<400;++i) {
                if(auto frame=viewport.read_scene_frame_capture())return std::move(*frame);
                Sleep(2);
            }
            throw std::runtime_error("No native foliage framebuffer readback");
        };
        const auto still=capture();
        require(viewport.asset_stats().native_meshes==2,"Foliage fixture meshes not loaded");
        require(green_pixels(still,0,still.width/2)>800 &&
                green_pixels(still,still.width/2,still.width)>800,
                "Foliage and rigid control must both appear in the framebuffer");
        // Regression: visual storms are not automatically hurricane-force wind.
        // The distinct hurricane preset must carry a genuinely stronger field.
        require(SkyWeatherDirector::preset("hurricane").wind_speed >= .17,
                "Hurricane wind profile must reach severe wind speeds");
        require(SkyWeatherDirector::preset("hurricane").wind_speed >
                2.*SkyWeatherDirector::preset("storm").wind_speed,
                "Hurricane profile must exceed standard storm wind");
        SkySettings severe_settings;
        severe_settings.enabled=true;
        severe_settings.cloud_speed=.10;
        severe_settings.wind_gustiness=0.;
        SkyEnvironment severe_sky{severe_settings};
        severe_sky.set_weather_preset("hurricane");
        require(severe_sky.wind_at({0.,0.,0.}).speed_mps>=39.,
                "Hurricane wind must reach the geometry deformation pipeline");
        SkySettings weather;
        weather.enabled=true;
        weather.cloud_speed=.3;
        weather.wind_gustiness=0.;
        weather.wind_heading_degrees=90.;
        SkyEnvironment sky{weather};
        viewport.set_world_wind(sky.wind_frame());
        const auto east=capture();
        weather.wind_heading_degrees=-90.;
        sky.configure(weather);
        viewport.set_world_wind(sky.wind_frame());
        const auto west=capture();
        const auto w=still.width,h=still.height;
        const auto swaying=changed(east,west,0,w/2,h/8,h/2);
        const auto roots=changed(east,west,0,w/2,h*67/100,h*71/100);
        const auto rigid=changed(east,west,w/2,w,0,h);
        const auto after_calm=changed(still,west,0,w/2,0,h);
        std::cout<<"foliage provider="<<viewport.renderer_provider_name()
            <<" moving_pixels="<<swaying<<" root_pixels="<<roots
            <<" rigid_pixels="<<rigid<<" calm_delta="<<after_calm<<"\n";
        require(swaying>300 && after_calm>150,"Foliage did not follow the wind");
        require(roots<55,"Foliage roots slid with the wind");
        require(rigid<15,"Wind moved the rigid control mesh");
    }catch(std::exception const& error) {
        std::cerr<<"Foliage wind QA failed: "<<error.what()<<"\n";
        status=1;
    }
    DestroyWindow(hwnd);
    UnregisterClassW(window_class.lpszClassName,instance);
    return status;
}
