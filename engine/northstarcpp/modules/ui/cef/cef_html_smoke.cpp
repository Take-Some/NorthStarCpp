// CEF HTML/CSS extension smoke: same engine.ui host, no browser-specific API.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <northstarcpp/ui_plugin.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
NorthStarUIString s(char const* value){
    return {value,static_cast<std::uint64_t>(std::strlen(value))};
}
NorthStarUIString s(std::string const& value){
    return {value.data(),static_cast<std::uint64_t>(value.size())};
}
std::string file(char const* filename){
    std::ifstream in(filename,std::ios::binary);
    if(!in)throw std::runtime_error(std::string("Missing UI VFS fixture: ")+filename);
    std::string contents((std::istreambuf_iterator<char>(in)),{});
    if(contents.empty()||contents.size()>262144)
        throw std::runtime_error("HTML/CSS fixture size out of bounds");
    return contents;
}
void require(bool pass,char const* why){if(!pass)throw std::runtime_error(why);}
void accepted(int code,NorthStarModule const* module,char const* what) {
    if(code==NORTHSTAR_UI_OK)return;
    throw std::runtime_error(std::string(what)+": "+std::to_string(code)+
        " "+(module->last_error?module->last_error():""));
}
struct Counter {
    unsigned clicked=0;
    NorthStarUIHandle target=0;
    std::string action;
    std::vector<std::string> changes;
};
void event(void* data,NorthStarUIEvent const* msg) {
    auto& counter=*static_cast<Counter*>(data);
    if(msg&&msg->kind==NORTHSTAR_UI_EVENT_CHANGE &&
       msg->target==counter.target &&
       msg->value.kind==NORTHSTAR_UI_VALUE_STRING &&
       msg->value.string.data && msg->value.string.length<=65536)
        counter.changes.emplace_back(msg->value.string.data,
                                     std::size_t(msg->value.string.length));
    if(msg&&msg->kind==NORTHSTAR_UI_EVENT_CLICK &&
       msg->target==counter.target) {
        ++counter.clicked;
        if(msg->value.kind==NORTHSTAR_UI_VALUE_STRING &&
           msg->value.string.data && msg->value.string.length<=64)
            counter.action.assign(msg->value.string.data,
                                  std::size_t(msg->value.string.length));
    }
}
struct Host {
    HMODULE dll=nullptr;
    NorthStarModule const* module=nullptr;
    NorthStarUIApi const* api=nullptr;
    NorthStarUIRasterApi const* raster=nullptr;
    NorthStarUIHtmlApi const* html=nullptr;
    NorthStarUIInputApi const* input=nullptr;
    NorthStarUIFrameApi const* frame=nullptr;
    void* ctx=nullptr;
    ~Host(){if(ctx)api->destroy_context(ctx);if(dll)FreeLibrary(dll);}
    void init(){
        dll=LoadLibraryW(L"ui_cef.dll");
        require(dll,"CEF provider unavailable");
        auto query=reinterpret_cast<NorthStarModuleQuery>(
            GetProcAddress(dll,"northstar_module_query"));
        require(query,"CEF module query unavailable");
        module=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,
                     NORTHSTARCPP_UI_ABI);
        auto const* r=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,
                            NORTHSTARCPP_UI_RASTER_ABI);
        auto const* h=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,
                            NORTHSTARCPP_UI_HTML_ABI);
        auto const* i=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,
                            NORTHSTARCPP_UI_INPUT_ABI);
        auto const* f=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,
                            NORTHSTARCPP_UI_FRAME_ABI);
        require(module && r && h && f && i &&
                module->api_size>=sizeof(NorthStarUIApi) &&
                r->api_size>=sizeof(NorthStarUIRasterApi) &&
                h->api_size>=sizeof(NorthStarUIHtmlApi) &&
                f->api_size>=sizeof(NorthStarUIFrameApi) &&
                i->api_size>=sizeof(NorthStarUIInputApi),
                "Missing common UI or HTML extension ABI");
        api=static_cast<NorthStarUIApi const*>(module->api);
        raster=static_cast<NorthStarUIRasterApi const*>(r->api);
        html=static_cast<NorthStarUIHtmlApi const*>(h->api);
        input=static_cast<NorthStarUIInputApi const*>(i->api);
        frame=static_cast<NorthStarUIFrameApi const*>(f->api);
        NorthStarUIConfig config{sizeof(config),0,nullptr};
        accepted(api->create_context(&config,&ctx),module,"create context");
        accepted(api->resize(ctx,640,410,1.f),module,"resize");
    }
    NorthStarUIHandle node(unsigned kind,NorthStarUIHandle parent,char const* name){
        NorthStarUIElement element{sizeof(element),kind,parent,s(name),0,0};
        NorthStarUIHandle result=0;
        accepted(api->create_element(ctx,&element,&result),module,"create element");
        return result;
    }
    void number(NorthStarUIHandle id,char const* key,double x){
        NorthStarUIValue property{};
        property.size=sizeof(property);
        property.kind=NORTHSTAR_UI_VALUE_NUMBER;
        property.number=x;
        accepted(api->set_property(ctx,id,s(key),&property),module,"set number");
    }
};
}
int main(){
    try {
        Host host;host.init();
        auto root=host.node(NORTHSTAR_UI_ROOT,0,"htmlRoot");
        auto panel=host.node(NORTHSTAR_UI_PANEL,root,"htmlPanel");
        host.number(root,"width",640);host.number(root,"height",410);
        host.number(panel,"width",640);host.number(panel,"height",410);
        auto fragment=file("assets/cef_provider_demo.html");
        auto stylesheet=file("assets/cef_provider_demo.css");
        // Negative validation: bad UTF8 and invalid handles cannot be loaded.
        std::string invalid_utf8(1,char(0xff));
        require(host.html->set_markup(host.ctx,panel,s(invalid_utf8))!=NORTHSTAR_UI_OK,
                "Invalid UTF8 markup was accepted");
        require(host.html->set_markup(host.ctx,999999,s(fragment))==NORTHSTAR_UI_NOT_FOUND,
                "Unknown HTML host panel was accepted");
        // Simulate typed engine.ui.documents.apply(): the generic core
        // writes string properties, the CEF provider delegates to ABI 5.
        NorthStarUIValue value{};
        value.size=sizeof(value);
        value.kind=NORTHSTAR_UI_VALUE_STRING;
        value.string=s(fragment);
        accepted(host.api->set_property(host.ctx,panel,s("html"),&value),
                 host.module,"NUI HTML property");
        value.string=s(stylesheet);
        accepted(host.api->set_property(host.ctx,panel,s("stylesheet"),&value),
                 host.module,"NUI CSS property");
        uint64_t serialBefore=0,serialPainted=0,serialCss=0;
        accepted(host.frame->get_serial(host.ctx,&serialBefore),host.module,
                 "Frame serial before paint");
        require(serialBefore>0,"Frame serial zero is reserved");
        Counter count{};count.target=panel;
        accepted(host.api->set_event_callback(host.ctx,event,&count),host.module,"callback");
        std::vector<std::uint8_t> pixels(640*410*4);
        auto color=[&](int x,int y) {
            auto offset=(std::size_t(y)*640u+std::size_t(x))*4u;
            return std::uint32_t(pixels[offset])<<16 |
                   std::uint32_t(pixels[offset+1])<<8 |
                   std::uint32_t(pixels[offset+2]);
        };
        std::uint32_t original=0;
        for(int i=0;i<500;++i){
            accepted(host.api->pump_events(host.ctx),host.module,"pump");
            accepted(host.raster->draw_rgba(host.ctx,pixels.data(),640*4,640,410),
                     host.module,"raster");
            original=color(8,8);
            if(original==0x0f1b2d)break;
            Sleep(10);
        }
        require(original==0x0f1b2d,"External stylesheet was not rendered by Chromium");
        accepted(host.frame->get_serial(host.ctx,&serialPainted),host.module,
                 "Frame serial after paint");
        require(serialPainted>serialBefore,"CEF paint must advance frame serial");
        for(int i=0;i<4;++i) {
            accepted(host.raster->draw_rgba(host.ctx,pixels.data(),640*4,640,410),
                     host.module,"Repeated identical raster read");
            uint64_t current=0;
            accepted(host.frame->get_serial(host.ctx,&current),host.module,
                     "Unchanged frame serial");
            require(current==serialPainted,
                    "Framebuffer reads must not change paint generation");
        }
        // A CSS-only hot reload must NOT replace markup or lose event bindings.
        auto overridden=stylesheet+
            "\n.northstar-cef-shell{background:rgb(88,31,66)!important;}\n";
        accepted(host.html->set_stylesheet(host.ctx,s(overridden)),host.module,
                 "CSS hot reload");
        std::uint32_t updated=0;
        for(int i=0;i<400;++i){
            accepted(host.api->pump_events(host.ctx),host.module,"pump CSS");
            accepted(host.raster->draw_rgba(host.ctx,pixels.data(),640*4,640,410),
                     host.module,"raster CSS");
            updated=color(8,8);
            if(updated==0x581f42)break;
            Sleep(10);
        }
        require(updated==0x581f42,"Live CSS edit did not change Chromium pixels");
        accepted(host.frame->get_serial(host.ctx,&serialCss),host.module,
                 "Frame serial after CSS");
        require(serialCss>serialPainted,"CSS repaint must advance frame serial");
        // Restore the visual theme and send a real Chromium mouse click.
        accepted(host.html->set_stylesheet(host.ctx,s(stylesheet)),host.module,
                 "restore CSS");
        for(int i=0;i<20;++i){host.api->pump_events(host.ctx);Sleep(10);}
        accepted(host.raster->pointer(host.ctx,115,283,2),host.module,"move");
        accepted(host.raster->pointer(host.ctx,115,283,1),host.module,"press");
        for(int i=0;i<9;++i){host.api->pump_events(host.ctx);Sleep(10);}
        accepted(host.raster->pointer(host.ctx,115,283,0),host.module,"release");
        for(int i=0;i<250 && count.clicked==0;++i){
            host.api->pump_events(host.ctx);Sleep(10);
        }
        require(count.clicked==1,"HTML button did not reach engine.ui event callback");
        require(count.action=="launch","HTML data-action did not cross engine.ui IPC");
        // Exercise real Chromium HTML5 forms through the SAME panel/IPC ABI.
        const auto forms=file("assets/cef_controls_smoke.html")+
            "<div data-ns-material='control-test' style='position:absolute;"
            "left:360px;top:300px;width:110px;height:70px;'></div>";
        accepted(host.html->set_markup(host.ctx,panel,s(forms)),host.module,
                 "forms HTML");
        accepted(host.html->set_stylesheet(host.ctx,s("")),host.module,
                 "forms CSS reset");
        std::uint32_t formColor=0;
        for(int i=0;i<350;++i) {
            accepted(host.api->pump_events(host.ctx),host.module,"forms pump");
            accepted(host.raster->draw_rgba(host.ctx,pixels.data(),640*4,640,410),
                     host.module,"forms raster");
            formColor=color(5,5);
            if(formColor==0x182132)break;
            Sleep(10);
        }
        require(formColor==0x182132,"Chromium HTML5 form fixture did not paint");
        // DOM layout metadata must cross the *same* CEF IPC bridge as forms.
        for(int i=0;i<80;++i){host.api->pump_events(host.ctx);Sleep(10);}
        auto layoutEvent=std::find_if(count.changes.begin(),count.changes.end(),
            [](std::string const& data) {
                return data.find("\"ns_material_layout\":1")!=std::string::npos &&
                       data.find("control-test")!=std::string::npos;
            });
        require(layoutEvent!=count.changes.end(),
                "CEF DOM GPU material layout did not cross engine.ui IPC");
        auto click=[&](float x,float y) {
            accepted(host.raster->pointer(host.ctx,x,y,2),host.module,"form move");
            accepted(host.raster->pointer(host.ctx,x,y,1),host.module,"form press");
            for(int i=0;i<9;++i){host.api->pump_events(host.ctx);Sleep(10);}
            accepted(host.raster->pointer(host.ctx,x,y,0),host.module,"form release");
            for(int i=0;i<45;++i){host.api->pump_events(host.ctx);Sleep(10);}
        };
        auto hasChange=[&](char const* field,char const* payload) {
            const std::string control=std::string("\"control\":\"")+field+"\"";
            return std::any_of(count.changes.begin(),count.changes.end(),
                [&](std::string const& change) {
                    return change.find(control)!=std::string::npos &&
                           change.find(payload)!=std::string::npos;
                });
        };
        click(30,29);
        require(hasChange("enable","\"checked\":true"),
                "Checkbox checked=true was not delivered by Chromium IPC");
        click(30,79);
        require(hasChange("modeA","\"value\":\"manual\""),
                "Radio checked selection was not delivered by Chromium IPC");
        click(120,132);
        require(hasChange("brightness","\"type\":\"range\""),
                "Slider range input did not cross Chromium IPC");
        click(55,190);
        accepted(host.input->keyboard(host.ctx,VK_DOWN,1,s("")),
                 host.module,"select arrow down");
        accepted(host.input->keyboard(host.ctx,VK_DOWN,0,s("")),
                 host.module,"select arrow release");
        accepted(host.input->keyboard(host.ctx,VK_RETURN,1,s("")),
                 host.module,"select enter");
        accepted(host.input->keyboard(host.ctx,VK_RETURN,0,s("")),
                 host.module,"select enter release");
        for(int i=0;i<85;++i){host.api->pump_events(host.ctx);Sleep(10);}
        require(hasChange("quality","\"type\":\"select-one\""),
                "HTML select/combobox change did not cross Chromium IPC");
        uint64_t beforeResize=0,afterResize=0;
        accepted(host.frame->get_serial(host.ctx,&beforeResize),host.module,
                 "Frame serial before resize");
        accepted(host.api->resize(host.ctx,640,409,1.f),host.module,
                 "Resize invalidation");
        accepted(host.frame->get_serial(host.ctx,&afterResize),host.module,
                 "Frame serial after resize");
        require(afterResize>beforeResize,"Resize must invalidate uploaded frame");
        std::printf("CEF HTML/CSS PASS: external VFS-style assets, CSS hot reload, "
                    "RGB %06x -> %06x, click=%u\n",original,updated,count.clicked);
        return 0;
    }catch(std::exception const& e){
        std::fprintf(stderr,"CEF HTML/CSS FAIL: %s\n",e.what());
        return 1;
    }
}
