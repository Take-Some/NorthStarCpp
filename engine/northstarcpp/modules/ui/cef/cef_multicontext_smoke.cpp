// Two independent Chromium browser contexts in one engine.ui provider.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <northstarcpp/ui_plugin.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
NorthStarUIString ns(char const* x) {
    return {x,static_cast<std::uint64_t>(std::strlen(x))};
}
struct State { unsigned clicks=0;NorthStarUIHandle button=0; };
void on_event(void* user,NorthStarUIEvent const* event) {
    auto& state=*static_cast<State*>(user);
    if(event && event->kind==NORTHSTAR_UI_EVENT_CLICK &&
       event->target==state.button)++state.clicks;
}
bool good(int code,NorthStarModule const* module,char const* what) {
    if(code==NORTHSTAR_UI_OK)return true;
    std::fprintf(stderr,"%s: %d: %s\n",what,code,
        module->last_error?module->last_error():"unknown");
    return false;
}
bool make_tree(NorthStarUIApi const& ui,NorthStarModule const* module,
               void* context,State& state,char const* label) {
    auto create=[&](unsigned kind,NorthStarUIHandle parent,
                    char const* name,NorthStarUIHandle& handle) {
        NorthStarUIElement el{sizeof(el),kind,parent,ns(name),0,0};
        return good(ui.create_element(context,&el,&handle),module,"create");
    };
    auto number=[&](NorthStarUIHandle id,char const* prop,double x) {
        NorthStarUIValue val{};
        val.size=sizeof(val);val.kind=NORTHSTAR_UI_VALUE_NUMBER;val.number=x;
        return good(ui.set_property(context,id,ns(prop),&val),module,"number");
    };
    auto string=[&](NorthStarUIHandle id,char const* prop,char const* value) {
        NorthStarUIValue val{};
        val.size=sizeof(val);val.kind=NORTHSTAR_UI_VALUE_STRING;
        val.string=ns(value);
        return good(ui.set_property(context,id,ns(prop),&val),module,"text");
    };
    NorthStarUIHandle root=0;
    return create(NORTHSTAR_UI_ROOT,0,"root",root) &&
           create(NORTHSTAR_UI_BUTTON,root,"action",state.button) &&
           number(state.button,"x",10) &&
           number(state.button,"y",12) &&
           number(state.button,"width",180) &&
           number(state.button,"height",40) &&
           string(state.button,"text",label);
}
bool tap(NorthStarUIApi const& ui,NorthStarUIRasterApi const& raster,
         NorthStarModule const* module,void* context) {
    if(!good(raster.pointer(context,25,30,2),module,"move") ||
       !good(raster.pointer(context,25,30,1),module,"down"))return false;
    for(int i=0;i<8;++i){ui.pump_events(context);Sleep(10);}
    return good(raster.pointer(context,25,30,0),module,"up");
}
} // namespace
int main() {
    auto library=LoadLibraryW(L"ui_cef.dll");
    if(!library)return 2;
    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(library,"northstar_module_query"));
    auto module=query?query(NORTHSTARCPP_MODULE_ABI,
                           NORTHSTARCPP_CAPABILITY_UI,NORTHSTARCPP_UI_ABI):nullptr;
    auto extension=query?query(NORTHSTARCPP_MODULE_ABI,
                              NORTHSTARCPP_CAPABILITY_UI,NORTHSTARCPP_UI_RASTER_ABI):nullptr;
    if(!module||!extension)return 3;
    auto const& ui=*static_cast<NorthStarUIApi const*>(module->api);
    auto const& raster=*static_cast<NorthStarUIRasterApi const*>(extension->api);
    NorthStarUIConfig config{sizeof(config),0,nullptr};
    void* a=nullptr,*b=nullptr,*c=nullptr;
    State one,two,three;
    bool success=false;
    do {
        if(!good(ui.create_context(&config,&a),module,"create A"))break;
        if(!good(ui.create_context(&config,&b),module,"create B"))break;
        if(!good(ui.resize(a,280,160,1),module,"resize A")||
           !good(ui.resize(b,420,220,1),module,"resize B"))break;
        if(!good(ui.set_event_callback(a,on_event,&one),module,"callback A")||
           !good(ui.set_event_callback(b,on_event,&two),module,"callback B")||
           !make_tree(ui,module,a,one,"Browser A")||
           !make_tree(ui,module,b,two,"Browser B"))break;
        std::vector<std::uint8_t> pixels_a(280*160*4),pixels_b(420*220*4);
        bool painted_a=false,painted_b=false;
        for(int i=0;i<440 && !(painted_a&&painted_b);++i) {
            if(!good(ui.pump_events(a),module,"pump A") ||
               !good(ui.pump_events(b),module,"pump B") ||
               !good(raster.draw_rgba(a,pixels_a.data(),280*4,280,160),
                     module,"raster A") ||
               !good(raster.draw_rgba(b,pixels_b.data(),420*4,420,220),
                     module,"raster B"))break;
            for(std::size_t j=3;j<pixels_a.size();j+=4)
                if(pixels_a[j]){painted_a=true;break;}
            for(std::size_t j=3;j<pixels_b.size();j+=4)
                if(pixels_b[j]){painted_b=true;break;}
            Sleep(10);
        }
        if(!(painted_a&&painted_b)) {
            std::fprintf(stderr,"Two CEF browsers did not both paint\n");break;
        }
        if(!tap(ui,raster,module,a)||!tap(ui,raster,module,b))break;
        for(int i=0;i<220 && (one.clicks<1||two.clicks<1);++i) {
            ui.pump_events(a);ui.pump_events(b);Sleep(10);
        }
        if(one.clicks!=1||two.clicks!=1){
            std::fprintf(stderr,"Independent events fail A=%u B=%u\n",
                         one.clicks,two.clicks);break;
        }
        // Closing A must not close the independent B or shut down libcef.dll.
        if(!good(ui.destroy_context(a),module,"destroy A"))break;
        a=nullptr;
        // Editor-style reopen: a new browser C can be created while B
        // survives. It must not inherit A's DOM, dimensions or callbacks.
        if(!good(ui.create_context(&config,&c),module,"create C") ||
           !good(ui.resize(c,360,190,1),module,"resize C") ||
           !good(ui.set_event_callback(c,on_event,&three),module,"callback C") ||
           !make_tree(ui,module,c,three,"Browser C"))break;
        std::vector<std::uint8_t> pixels_c(360*190*4);
        bool painted_c=false;
        for(int i=0;i<360 && !painted_c;++i){
            ui.pump_events(b);
            if(!good(ui.pump_events(c),module,"pump C") ||
               !good(raster.draw_rgba(c,pixels_c.data(),360*4,360,190),
                     module,"raster C"))break;
            for(std::size_t j=3;j<pixels_c.size();j+=4)
                if(pixels_c[j]){painted_c=true;break;}
            Sleep(10);
        }
        if(!painted_c||!tap(ui,raster,module,c))break;
        for(int i=0;i<220 && three.clicks<1;++i){
            ui.pump_events(c);ui.pump_events(b);Sleep(10);
        }
        if(three.clicks!=1||two.clicks!=1) {
            std::fprintf(stderr,"Reopened context isolation fail C=%u B=%u\n",
                         three.clicks,two.clicks);break;
        }
        if(!good(ui.destroy_context(c),module,"destroy C"))break;
        c=nullptr;
        if(!tap(ui,raster,module,b))break;
        for(int i=0;i<220 && two.clicks<2;++i) {
            ui.pump_events(b);Sleep(10);
        }
        if(two.clicks!=2 || one.clicks!=1) {
            std::fprintf(stderr,"Destroy isolation fail A=%u B=%u\n",
                         one.clicks,two.clicks);break;
        }
        success=true;
    }while(false);
    if(a&&!good(ui.destroy_context(a),module,"cleanup A"))success=false;
    if(c&&!good(ui.destroy_context(c),module,"cleanup C"))success=false;
    if(b&&!good(ui.destroy_context(b),module,"cleanup B"))success=false;
    // CefInitialize is process-lifetime; post-shutdown contexts are rejected.
    if(success) {
        void* forbidden=nullptr;
        auto code=ui.create_context(&config,&forbidden);
        if(code!=NORTHSTAR_UI_BACKEND_FAILURE || forbidden) {
            std::fprintf(stderr,"Unsafe CEF reinitialize was permitted\n");
            if(forbidden)ui.destroy_context(forbidden);
            success=false;
        }
    }
    FreeLibrary(library);
    if(success)std::puts("CEF multicontext smoke PASS: 2 concurrent browsers, re-open C while B survives, isolated callbacks");
    return success?0:1;
}
