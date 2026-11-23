// Interactive demonstration of the OPTIONAL CEF engine.ui provider.
// Both the window and the headless capture use the public engine.ui C ABI.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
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
constexpr int kWidth=900,kHeight=520;
NorthStarUIString str(const char* s) {
    return {s,static_cast<std::uint64_t>(std::strlen(s))};
}
struct Demo {
    HMODULE library=nullptr;
    NorthStarModule const* module=nullptr;
    NorthStarUIApi const* ui=nullptr;
    NorthStarUIRasterApi const* raster=nullptr;
    NorthStarUIInputApi const* input=nullptr;
    void* context=nullptr;
    NorthStarUIHandle action=0,reset=0,heading=0,status=0,form=0;
    HWND window=nullptr;
    unsigned clicks=0,events=0,inputEvents=0;
    bool changed=false,htmlMode=false;
    std::string last_text="No interactions yet";
    std::vector<std::uint8_t> rgba;
    std::vector<std::uint8_t> bgra;
    ~Demo() {
        if(context && ui) {
            auto const code=ui->destroy_context(context);
            if(code!=NORTHSTAR_UI_OK)
                std::fprintf(stderr,"CEF demo: destroy failed (%d): %s\n",
                    code,module&&module->last_error?module->last_error():"unknown");
        }
        if(library)FreeLibrary(library);
    }
    void require(int32_t code,const char* step) {
        if(code==NORTHSTAR_UI_OK)return;
        throw std::runtime_error(std::string(step)+": provider "+std::to_string(code)+
            " "+(module&&module->last_error?module->last_error():""));
    }
    NorthStarUIHandle node(std::uint32_t kind,NorthStarUIHandle parent,const char* name) {
        NorthStarUIElement element{sizeof(NorthStarUIElement),kind,parent,str(name),0,0};
        NorthStarUIHandle id=0;
        require(ui->create_element(context,&element,&id),"create_element");
        return id;
    }
    void number(NorthStarUIHandle h,const char* key,double value) {
        NorthStarUIValue property{};
        property.size=sizeof(property);
        property.kind=NORTHSTAR_UI_VALUE_NUMBER;
        property.number=value;
        require(ui->set_property(context,h,str(key),&property),"number property");
    }
    void color(NorthStarUIHandle h,const char* key,std::uint32_t rgba) {
        NorthStarUIValue property{};
        property.size=sizeof(property);
        property.kind=NORTHSTAR_UI_VALUE_COLOR_RGBA8;
        property.rgba8=rgba;
        require(ui->set_property(context,h,str(key),&property),"color property");
    }
    void text(NorthStarUIHandle h,const char* key,const char* value) {
        NorthStarUIValue property{};
        property.size=sizeof(property);
        property.kind=NORTHSTAR_UI_VALUE_STRING;
        property.string=str(value);
        require(ui->set_property(context,h,str(key),&property),"text property");
    }
    void placement(NorthStarUIHandle h,int x,int y,int w,int height) {
        number(h,"x",x);number(h,"y",y);
        number(h,"width",w);number(h,"height",height);
    }
    static void event(void* owner,NorthStarUIEvent const* event) {
        auto& d=*static_cast<Demo*>(owner);
        if(!event)return;
        ++d.events;
        if(event->kind==NORTHSTAR_UI_EVENT_CLICK) {
            if(event->target==d.action) {
                ++d.clicks;
                d.last_text="CEF: Chromium click -> IPC -> engine.ui callback";
                d.changed=!d.htmlMode;
            }else if(event->target==d.reset) {
                d.last_text="CEF callback: Reset requested";
                d.changed=true;
            }
        }else if(event->kind==NORTHSTAR_UI_EVENT_CHANGE &&
                 event->target==d.form) {
            ++d.inputEvents;
            d.last_text="CEF JS click + input: both IPC event paths confirmed";
            d.changed=true;
        }
        // No provider calls from callbacks: they run inside pump_events().
    }
    void init(bool useHtml=false) {
        htmlMode=useHtml;
        library=LoadLibraryW(L"ui_cef.dll");
        if(!library)throw std::runtime_error("ui_cef.dll not found beside demo");
        auto const query=reinterpret_cast<NorthStarModuleQuery>(
            GetProcAddress(library,"northstar_module_query"));
        if(!query)throw std::runtime_error("CEF module query unavailable");
        module=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,NORTHSTARCPP_UI_ABI);
        auto const* ext=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,
                              NORTHSTARCPP_UI_RASTER_ABI);
        auto const* in=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_UI,
                             NORTHSTARCPP_UI_INPUT_ABI);
        if(!module||!ext||!in || std::strcmp(module->provider,"cef")!=0 ||
           module->api_size<sizeof(NorthStarUIApi) ||
           ext->api_size<sizeof(NorthStarUIRasterApi) ||
           in->api_size<sizeof(NorthStarUIInputApi))
            throw std::runtime_error("CEF provider ABI extensions unavailable");
        ui=static_cast<NorthStarUIApi const*>(module->api);
        raster=static_cast<NorthStarUIRasterApi const*>(ext->api);
        input=static_cast<NorthStarUIInputApi const*>(in->api);
        NorthStarUIConfig config{sizeof(config),0,nullptr};
        require(ui->create_context(&config,&context),"create_context");
        require(ui->resize(context,kWidth,kHeight,1.f),"resize");
        require(ui->set_event_callback(context,&Demo::event,this),"event sink");
        if(htmlMode) {
            auto const* extHtml=query(NORTHSTARCPP_MODULE_ABI,
                                      NORTHSTARCPP_CAPABILITY_UI,
                                      NORTHSTARCPP_UI_HTML_ABI);
            if(!extHtml || extHtml->api_size<sizeof(NorthStarUIHtmlApi))
                throw std::runtime_error("CEF HTML ABI 5 unavailable");
            auto const* page=static_cast<NorthStarUIHtmlApi const*>(extHtml->api);
            auto read=[](char const* filename) {
                std::ifstream source(filename,std::ios::binary);
                if(!source)throw std::runtime_error(
                    std::string("Missing staged trusted HTML/CSS: ")+filename);
                std::string data((std::istreambuf_iterator<char>(source)),{});
                if(data.empty()||data.size()>262144)
                    throw std::runtime_error("Invalid HTML/CSS asset");
                return data;
            };
            auto markup=read("assets/cef_provider_demo.html");
            auto style=read("assets/cef_provider_demo.css");
            auto const root=node(NORTHSTAR_UI_ROOT,0,"cefHtmlRoot");
            placement(root,0,0,kWidth,kHeight);
            action=node(NORTHSTAR_UI_PANEL,root,"htmlPanel");
            placement(action,0,0,kWidth,kHeight);
            require(page->set_markup(context,action,
                {markup.data(),std::uint64_t(markup.size())}),"load HTML");
            require(page->set_stylesheet(context,
                {style.data(),std::uint64_t(style.size())}),"load CSS");
            rgba.resize(kWidth*kHeight*4);
            bgra.resize(rgba.size());
            return;
        }
        auto const root=node(NORTHSTAR_UI_ROOT,0,"cefRoot");
        color(root,"background",0x0b1222ff);
        placement(root,0,0,kWidth,kHeight);
        auto const shell=node(NORTHSTAR_UI_PANEL,root,"cefShell");
        placement(shell,16,18,kWidth-32,kHeight-36);
        color(shell,"background",0x172439ff);
        heading=node(NORTHSTAR_UI_TEXT,shell,"heading");
        placement(heading,24,20,760,48);
        text(heading,"text","NORTHSTAR  /  CEF PROVIDER");
        number(heading,"font_size",32);
        color(heading,"color",0xdef2ffff);
        auto const subtitle=node(NORTHSTAR_UI_TEXT,shell,"subtitle");
        placement(subtitle,24,79,810,28);
        text(subtitle,"text","Chromium OSR  |  engine.ui ABI 1  |  Raster 2  |  Input 3");
        color(subtitle,"color",0x7db3dfff);
        number(subtitle,"font_size",16);
        auto const rule=node(NORTHSTAR_UI_PANEL,shell,"rule");
        placement(rule,24,122,812,2);
        color(rule,"background",0x2e84cfff);
        auto const instructions=node(NORTHSTAR_UI_TEXT,shell,"instructions");
        placement(instructions,24,145,805,28);
        text(instructions,"text","This panel is rendered by Chromium, not by the native UI provider.");
        color(instructions,"color",0xd3e4f5ff);
        number(instructions,"font_size",16);

        action=node(NORTHSTAR_UI_BUTTON,shell,"testButton");
        placement(action,24,205,275,52);
        text(action,"text","SEND JS EVENT");
        color(action,"background",0x1672bbff);
        color(action,"color",0xffffffff);
        number(action,"font_size",17);
        reset=node(NORTHSTAR_UI_BUTTON,shell,"resetButton");
        placement(reset,322,205,206,52);
        text(reset,"text","RESET");
        color(reset,"background",0x34516bff);
        color(reset,"color",0xffffffff);
        number(reset,"font_size",17);
        form=node(NORTHSTAR_UI_INPUT,shell,"demoInput");
        placement(form,24,287,505,46);
        text(form,"value","Type in Chromium...");
        number(form,"font_size",16);
        status=node(NORTHSTAR_UI_TEXT,shell,"status");
        placement(status,24,358,810,38);
        text(status,"text",last_text.c_str());
        color(status,"color",0x75dfa6ff);
        number(status,"font_size",18);
        auto const foot=node(NORTHSTAR_UI_TEXT,shell,"foot");
        placement(foot,24,442,820,25);
        text(foot,"text","VFS + JavaScript -> Chromium IPC -> NorthStarUIEvent -> Host");
        color(foot,"color",0x81a3beff);
        number(foot,"font_size",14);
        rgba.resize(kWidth*kHeight*4);
        bgra.resize(rgba.size());
    }
    bool tick() {
        require(ui->pump_events(context),"pump_events");
        if(changed) {
            // A mutation after the callback returns; never re-enter Chromium.
            text(status,"text",last_text.c_str());
            changed=false;
        }
        require(raster->draw_rgba(context,rgba.data(),kWidth*4,kWidth,kHeight),
                "draw_rgba");
        bool painted=false;
        // Renderer returns straight-alpha RGBA; GDI expects an opaque BGRA DIB.
        for(std::size_t i=0;i<rgba.size();i+=4) {
            auto const alpha=unsigned(rgba[i+3]);
            painted|=alpha!=0;
            const unsigned bg[]={11,18,34};
            for(int c=0;c<3;++c) {
                auto const src=unsigned(rgba[i+(2-c)]);
                bgra[i+c]=static_cast<std::uint8_t>(
                    (src*alpha+bg[c]*(255-alpha)+127)/255);
            }
            bgra[i+3]=255;
        }
        if(window)InvalidateRect(window,nullptr,FALSE);
        return painted;
    }
    void pointer(float x,float y,unsigned phase) {
        require(raster->pointer(context,x,y,phase),"pointer");
    }
    void key(unsigned code,bool down) {
        require(input->keyboard(context,code,down?1:0,str("")),"keyboard");
    }
    void character(wchar_t ch) {
        char encoded[8]{};
        int length=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,
                                       &ch,1,encoded,8,nullptr,nullptr);
        if(length<1)throw std::runtime_error("Invalid UTF-16 character input");
        NorthStarUIString value{encoded,static_cast<std::uint64_t>(length)};
        require(input->keyboard(context,0,1,value),"character input");
    }
    void screenshot(char const* filename) {
        // Standard uncompressed BGRA BMP, top-down scanlines.
        std::ofstream output(filename,std::ios::binary|std::ios::trunc);
        if(!output)throw std::runtime_error("Cannot create BMP capture");
        auto put16=[&](std::uint16_t n){output.put(char(n));output.put(char(n>>8));};
        auto put32=[&](std::uint32_t n){put16(n&0xffff);put16(n>>16);};
        auto const pixels=static_cast<std::uint32_t>(bgra.size());
        put16(0x4d42);put32(54+pixels);put16(0);put16(0);put32(54);
        put32(40);put32(kWidth);put32(std::uint32_t(-kHeight));
        put16(1);put16(32);put32(0);put32(pixels);
        put32(3780);put32(3780);put32(0);put32(0);
        output.write(reinterpret_cast<char const*>(bgra.data()),bgra.size());
        if(!output)throw std::runtime_error("Failed writing BMP");
    }
    int headlessHtml() {
        bool painted=false;
        for(int i=0;i<440;++i) {
            painted|=tick();
            if(painted && i>48)break;
            Sleep(10);
        }
        if(!painted)throw std::runtime_error("CEF HTML/CSS did not paint");
        for(int i=0;i<25;++i){tick();Sleep(10);}
        screenshot("northstar_cef_html_demo.bmp");
        std::puts("NorthStarCpp CEF HTML/CSS demo: PASS capture=northstar_cef_html_demo.bmp");
        return 0;
    }
    int headless() {
        bool painted=false;
        for(int i=0;i<500;++i) {
            painted|=tick();
            if(painted && i>30)break;
            Sleep(10);
        }
        if(!painted)throw std::runtime_error("CEF did not paint a UI frame");
        pointer(75,248,2); // root(16,18) + shell button(24,205)
        pointer(75,248,1);
        for(int i=0;i<10;++i){tick();Sleep(10);}
        pointer(75,248,0);
        for(int i=0;i<300 && !clicks;++i){tick();Sleep(10);}
        if(!clicks)throw std::runtime_error("Chromium DOM click did not cross IPC");
        // The status text is updated after returning from the callback.
        for(int i=0;i<30;++i){tick();Sleep(10);}
        // Focus the Chromium <input> and send one real character.
        pointer(100,333,2);
        pointer(100,333,1);
        for(int i=0;i<6;++i){tick();Sleep(10);}
        pointer(100,333,0);
        for(int i=0;i<9;++i){tick();Sleep(10);}
        character(L'K');
        for(int i=0;i<180 && !inputEvents;++i){tick();Sleep(10);}
        if(!inputEvents)
            throw std::runtime_error("Chromium input did not cross JS -> Host IPC");
        for(int i=0;i<15;++i){tick();Sleep(10);}
        // Verify a status-text update does not discard Chromium input focus.
        character(L'S');
        for(int i=0;i<180 && inputEvents<2;++i){tick();Sleep(10);}
        if(inputEvents<2)
            throw std::runtime_error("Incremental UI update lost Chromium input focus");
        const char* preedit=reinterpret_cast<const char*>(u8"Пр");
        const char* commit=reinterpret_cast<const char*>(u8"Привет");
        require(input->composition(context,str(preedit),0),"IME preedit");
        for(int i=0;i<12;++i){tick();Sleep(10);}
        require(input->composition(context,str(commit),1),"IME commit");
        for(int i=0;i<180 && inputEvents<3;++i){tick();Sleep(10);}
        if(inputEvents<3)
            throw std::runtime_error("Chromium Unicode IME commit did not emit input event");
        uint64_t required=0;
        require(ui->get_property_json(context,form,str("value"),nullptr,0,&required),
                "IME property size");
        std::vector<char> property(required);
        require(ui->get_property_json(context,form,str("value"),property.data(),
                                      required,&required),"IME property value");
        if(std::string(property.data()).find(commit)==std::string::npos)
            throw std::runtime_error("Committed Unicode missing from UI model");
        for(int i=0;i<35;++i){tick();Sleep(10);}
        screenshot("northstar_cef_demo.bmp");
        std::printf("NorthStarCpp CEF demo: PASS provider=cef clicks=%u input=%u events=%u capture=northstar_cef_demo.bmp\n",
                    clicks,inputEvents,events);
        return 0;
    }
};
LRESULT CALLBACK window_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    auto* demo=reinterpret_cast<Demo*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    switch(msg) {
        case WM_NCCREATE: {
            auto* create=reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            return TRUE;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            auto dc=BeginPaint(hwnd,&ps);
            if(demo&&!demo->bgra.empty()) {
                RECT bounds{};GetClientRect(hwnd,&bounds);
                BITMAPINFO info{};
                info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth=kWidth;
                info.bmiHeader.biHeight=-kHeight;
                info.bmiHeader.biPlanes=1;
                info.bmiHeader.biBitCount=32;
                info.bmiHeader.biCompression=BI_RGB;
                StretchDIBits(dc,0,0,bounds.right,bounds.bottom,
                    0,0,kWidth,kHeight,demo->bgra.data(),&info,DIB_RGB_COLORS,SRCCOPY);
            }
            EndPaint(hwnd,&ps);
            return 0;
        }
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            if(demo&&demo->window) {
                RECT area{};GetClientRect(hwnd,&area);
                float x=float(GET_X_LPARAM(lp))*kWidth/std::max(1L,area.right);
                float y=float(GET_Y_LPARAM(lp))*kHeight/std::max(1L,area.bottom);
                try {demo->pointer(x,y,msg==WM_MOUSEMOVE?2:msg==WM_LBUTTONDOWN?1:0);}
                catch(std::exception const& e){std::fprintf(stderr,"%s\n",e.what());}
                if(msg==WM_LBUTTONDOWN)SetFocus(hwnd);
            }
            return 0;
        case WM_KEYDOWN:case WM_KEYUP:
            if(demo&&demo->input) {
                try{demo->key(static_cast<unsigned>(wp),msg==WM_KEYDOWN);}
                catch(std::exception const& e){std::fprintf(stderr,"%s\n",e.what());}
            }
            return 0;
        case WM_CHAR:
            if(demo&&demo->input) {
                try {demo->character(static_cast<wchar_t>(wp));}
                catch(std::exception const& e){std::fprintf(stderr,"%s\n",e.what());}
            }
            return 0;
        case WM_CLOSE:DestroyWindow(hwnd);return 0;
        case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
} // namespace

int main(int argc,char** argv) {
    try {
        Demo demo;
        bool const html=argc>=2 && (
            std::strcmp(argv[1],"--html")==0 ||
            std::strcmp(argv[1],"--headless-html")==0);
        demo.init(html);
        if(argc>=2&&std::strcmp(argv[1],"--headless-html")==0)
            return demo.headlessHtml();
        if(argc>=2&&std::strcmp(argv[1],"--headless")==0)
            return demo.headless();
        WNDCLASSW klass{};
        klass.hInstance=GetModuleHandleW(nullptr);
        klass.lpfnWndProc=window_proc;
        klass.lpszClassName=L"NorthStarCefDemo";
        klass.hCursor=LoadCursor(nullptr,IDC_ARROW);
        if(!RegisterClassW(&klass))throw std::runtime_error("RegisterClass failed");
        demo.window=CreateWindowExW(0,klass.lpszClassName,
            html?L"NorthStarCpp | HTML5 + CSS3 (CEF engine.ui)" :
                 L"NorthStarCpp | CEF engine.ui Provider Demo",
            WS_OVERLAPPEDWINDOW|WS_VISIBLE,CW_USEDEFAULT,CW_USEDEFAULT,
            920,566,nullptr,nullptr,klass.hInstance,&demo);
        if(!demo.window)throw std::runtime_error("CreateWindow failed");
        MSG msg{};
        for(;;) {
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                if(msg.message==WM_QUIT)return int(msg.wParam);
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            demo.tick();
            Sleep(16);
        }
    }catch(std::exception const& e) {
        std::fprintf(stderr,"NorthStarCpp CEF demo: %s\n",e.what());
        return 1;
    }
}
