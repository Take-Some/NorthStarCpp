// Real GPU acceptance for the persistent editor-origin indicator.
// Unlike Win32 HWND/z-order tests, compare actual post-compositor swapchain
// pixels with and without the host badge through engine.render capture ABI.
#include <windows.h>
#include <northstarcpp/scene.hpp>
#include "viewport.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool pass,char const* message) {
    if(!pass)throw std::runtime_error(message);
}
std::size_t pixelChanges(northstarcpp::Viewport::CapturedFrame const& a,
                         northstarcpp::Viewport::CapturedFrame const& b,
                         unsigned minX,unsigned minY,unsigned maxX,unsigned maxY) {
    check(a.width==b.width && a.height==b.height,
          "GPU capture size changed unexpectedly");
    maxX=std::min(maxX,a.width);
    maxY=std::min(maxY,a.height);
    std::size_t count=0;
    for(unsigned y=minY;y<maxY;++y)
        for(unsigned x=minX;x<maxX;++x) {
            auto const p=(std::size_t(y)*a.width+x)*4u;
            unsigned delta=0;
            for(int channel=0;channel<3;++channel)
                delta+=unsigned(std::abs(int(a.rgba[p+channel])-
                                         int(b.rgba[p+channel])));
            if(delta>38)++count;
        }
    return count;
}
northstarcpp::UiDocument projectHud(char const* name,std::uint32_t color) {
    using namespace northstarcpp;
    UiDocument doc;
    UiDocumentNode panel;
    panel.id=name;panel.kind=NORTHSTAR_UI_PANEL;
    UiPropertyValue x;x.kind=NORTHSTAR_UI_VALUE_NUMBER;x.number=0;
    UiPropertyValue y;y.kind=NORTHSTAR_UI_VALUE_NUMBER;y.number=0;
    UiPropertyValue w;w.kind=NORTHSTAR_UI_VALUE_NUMBER;w.number=900;
    UiPropertyValue h;h.kind=NORTHSTAR_UI_VALUE_NUMBER;h.number=110;
    UiPropertyValue bg;bg.kind=NORTHSTAR_UI_VALUE_COLOR_RGBA8;bg.rgba=color;
    panel.properties={{"x_percent",x},{"y_percent",y},
                      {"width",w},{"height",h},{"background",bg}};
    doc.nodes.push_back(std::move(panel));
    return doc;
}
}
int main() {
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=DefWindowProcW;
    wc.lpszClassName=L"NorthStarPieBadgeActualGpuSmoke";
    if(!RegisterClassW(&wc))return 2;
    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,
        L"NorthStar PIE badge pixel QA",WS_OVERLAPPEDWINDOW,
        120,120,900,570,nullptr,nullptr,instance,nullptr);
    if(!hwnd)return 3;
    ShowWindow(hwnd,SW_SHOWNORMAL);UpdateWindow(hwnd);
    int code=0;
    try {
        using namespace northstarcpp;
        Viewport viewport(hwnd,true); // D3D12 WARP or explicit test provider
        Scene scene;scene.version=3;scene.name="PIE GPU badge test";
        SceneObject cube;
        cube.node.id=7010001;
        cube.name="GPU badge reference geometry";
        cube.node.visible=true;
        cube.node.collision=false;
        cube.position={0.f,0.f,4.f};
        cube.size=1.5f;
        cube.color=0x488aba;
        scene.objects.push_back(std::move(cube));
        std::cout<<"badge GPU capture provider="
                 <<viewport.renderer_provider_name()<<"\n";
        auto capture=[&]() {
            check(viewport.request_scene_frame_capture(),
                  "GPU readback extension unavailable");
            viewport.draw(scene,-2,false,nullptr,nullptr,false,
                          nullptr,nullptr,false);
            auto result=viewport.read_scene_frame_capture();
            check(bool(result),"post-present GPU capture unavailable");
            check(result->width>=400 && result->height>=300,
                  "Unexpected viewport capture size");
            return *result;
        };
        auto const plain=capture();
        viewport.set_play_in_editor_indicator(true);
        auto const first=capture();
        auto const initial=pixelChanges(plain,first,14,14,252,54);
        check(initial>1000,"GPU badge not present over empty game UI");

        viewport.set_ui_document(projectHud("gameA",0x772222ff));
        auto const projectA=capture();
        viewport.set_ui_document(projectHud("gameB",0x117744ff));
        auto const projectB=capture();
        viewport.set_ui_document({});
        auto const cleared=capture();
        const auto restored=pixelChanges(plain,cleared,14,14,252,54);
        check(restored>1000,"Host badge disappeared after HUD clear");
        // The most important assertion: the upper-left label is identical
        // after HUD replacement and reset, not merely the same HWND.
        auto const residual=pixelChanges(first,cleared,14,14,252,54);
        check(residual<20,"PIE badge pixels changed after game HUD reset");
        // Look for background panel and yellow accent, both visible in the
        // *GPU* capture even with unrelated project UI beneath it.
        auto const stripe=(std::size_t(22)*projectB.width+17u)*4u;
        auto const yellow=projectB.rgba[stripe] >
            projectB.rgba[stripe+2]+70 &&
            projectB.rgba[stripe+1] > projectB.rgba[stripe+2]+40;
        check(yellow,"Actual GPU frame missing badge gold accent");
        std::size_t glyphPixels=0;
        for(unsigned y=18;y<49;++y)for(unsigned x=31;x<247;++x) {
            auto const index=(std::size_t(y)*projectB.width+x)*4u;
            if(projectB.rgba[index]>175 &&
               projectB.rgba[index+1]>175 &&
               projectB.rgba[index+2]>175)++glyphPixels;
        }
        check(glyphPixels>85,"GPU compositor has badge panel but missing text");
        std::cout<<"PIE GPU badge text_pixels="<<glyphPixels<<"\\n";
        std::cout<<"PIE GPU badge provider="<<viewport.renderer_provider_name()
                 <<" initialChanged="<<initial<<" afterHudReset="<<restored
                 <<" residual="<<residual<<" stripe=yellow"
                 <<" frames=5 result=PASS\n";
        (void)projectA;
    }catch(std::exception const& error) {
        std::cerr<<"PIE GPU badge FAIL: "<<error.what()<<"\n";
        code=4;
    }
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName,instance);
    return code;
}
