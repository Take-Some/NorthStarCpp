// Opt-in CEF integration smoke. Must run with CEF Release/Resources staged.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <northstarcpp/ui_plugin.h>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
int clicks=0;
const NorthStarModule* provider_module=nullptr;
void callback(void*,const NorthStarUIEvent* event) {
    if(event && event->kind==NORTHSTAR_UI_EVENT_CLICK) ++clicks;
}
bool ok(int result,const char* stage) {
    if(result==NORTHSTAR_UI_OK)return true;
    std::fprintf(stderr,"%s failed, status=%d, detail=%s\n",stage,result,
        provider_module&&provider_module->last_error?provider_module->last_error():"none");
    return false;
}
NorthStarUIString text(const char* value) {
    return {value,static_cast<uint64_t>(std::strlen(value))};
}
}
int main() {
    HMODULE library=LoadLibraryW(L"ui_cef.dll");
    if(!library) {
        std::fprintf(stderr,"Cannot load ui_cef.dll: %lu\n",GetLastError());return 1;
    }
    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(library,"northstar_module_query"));
    if(!query)return 2;
    auto base=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,NORTHSTARCPP_UI_ABI);
    auto raster=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,NORTHSTARCPP_UI_RASTER_ABI);
    auto input=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,NORTHSTARCPP_UI_INPUT_ABI);
    if(!base||!raster||!input||
        base->api_size<sizeof(NorthStarUIApi)||
        raster->api_size<sizeof(NorthStarUIRasterApi)||
        input->api_size<sizeof(NorthStarUIInputApi))return 3;
    provider_module=base;
    const auto* ui=static_cast<const NorthStarUIApi*>(base->api);
    const auto* bitmap=static_cast<const NorthStarUIRasterApi*>(raster->api);
    NorthStarUIConfig config{sizeof(config),0,nullptr};
    void* context=nullptr;
    if(!ok(ui->create_context(&config,&context),"create_context"))return 4;
    bool success = false;
    do {
        if(!ok(ui->set_event_callback(context,callback,nullptr),"set_callback"))break;
        if(!ok(ui->resize(context,320,180,1.0f),"resize"))break;
        NorthStarUIHandle root=0,button=0;
        auto root_config=NorthStarUIElement{sizeof(NorthStarUIElement),NORTHSTAR_UI_ROOT,0,text("root"),0,0};
        if(!ok(ui->create_element(context,&root_config,&root),"create root"))break;
        auto button_config=NorthStarUIElement{sizeof(NorthStarUIElement),NORTHSTAR_UI_BUTTON,root,text("button"),0,0};
        if(!ok(ui->create_element(context,&button_config,&button),"create button"))break;
        NorthStarUIValue label{};
        label.size=sizeof(label);label.kind=NORTHSTAR_UI_VALUE_STRING;label.string=text("Click CEF");
        if(!ok(ui->set_property(context,button,text("text"),&label),"button text"))break;
        NorthStarUIValue width{};
        width.size=sizeof(width);width.kind=NORTHSTAR_UI_VALUE_NUMBER;width.number=120;
        if(!ok(ui->set_property(context,button,text("width"),&width),"button width"))break;
        width.number=28;
        if(!ok(ui->set_property(context,button,text("height"),&width),"button height"))break;
        width.number=4;
        if(!ok(ui->set_property(context,button,text("x"),&width),"button x")||
           !ok(ui->set_property(context,button,text("y"),&width),"button y"))break;
        NorthStarUIRect hit{};
        if(!ok(bitmap->get_rect(context,button,&hit),"CEF hit rectangle")||
           hit.x!=4.f||hit.y!=4.f||hit.width!=120.f||hit.height!=28.f)break;
        uint64_t required=0;
        if(!ok(ui->get_property_json(context,button,text("text"),nullptr,0,&required),"property length")
           ||required!=12)break;
        std::vector<uint8_t> image(320*180*4);
        bool painted=false;
        for(unsigned i=0;i<400;++i) {
            if(!ok(ui->pump_events(context),"pump"))break;
            if(!ok(bitmap->draw_rgba(context,image.data(),320*4,320,180),"raster"))break;
            for(size_t j=3;j<image.size();j+=4)if(image[j]!=0){painted=true;break;}
            if(painted)break;
            Sleep(10);
        }
        if(!painted) { std::fprintf(stderr,"CEF did not paint a nontransparent pixel\n");break; }
        bitmap->pointer(context,20,20,2);
        bitmap->pointer(context,20,20,1);
        // Browser input is asynchronous; allow Chromium to process button-down
        // before queuing the matching button-up event.
        for(unsigned i=0;i<8;++i){ui->pump_events(context);Sleep(10);}
        bitmap->pointer(context,20,20,0);
        for(unsigned i=0;i<200 && clicks==0;++i) {
            ui->pump_events(context);
            Sleep(10);
        }
        if(clicks==0) { std::fprintf(stderr,"CEF DOM click not delivered\n");break; }
        success=true;
    }while(false);
    if(!ok(ui->destroy_context(context),"destroy_context"))success=false;
    FreeLibrary(library);
    if(success) std::puts("NorthStarCpp CEF OSR smoke: OK");
    return success?0:5;
}
