// GNU GCC / MinGW-w64 CEF OSR provider. No C++ Chromium ABI is used.
// Experimental C API implementation: one trusted document/context per process.
#include <windows.h>
#include <northstarcpp/ui_plugin.h>
#include "include/capi/cef_app_capi.h"
#include "include/capi/cef_browser_process_handler_capi.h"
#include "include/cef_api_hash.h"
#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_client_capi.h"
#include "include/capi/cef_render_handler_capi.h"
#include "include/capi/cef_life_span_handler_capi.h"
#include "include/capi/cef_load_handler_capi.h"
#include "include/capi/cef_display_handler_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_process_message_capi.h"
#include "include/capi/cef_values_capi.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <string>
#include <vector>

namespace {
namespace fs=std::filesystem;
thread_local std::string last_error_text;
const char* last_error() noexcept {return last_error_text.c_str();}
int32_t fail(int32_t status,const char* reason) {last_error_text=reason;return status;}
template<class F> int32_t guarded(F&& f) noexcept {
    last_error_text.clear();
    try{return f();}
    catch(const std::exception& e){return fail(NORTHSTAR_UI_BACKEND_FAILURE,e.what());}
    catch(...){return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF C API provider exception");}
}
bool check(NorthStarUIString s){return s.length<=1048576 && (!s.length || s.data);}
std::string copy(NorthStarUIString s){return s.length ? std::string(s.data,static_cast<size_t>(s.length)) : std::string{};}
bool value_ok(const NorthStarUIValue* v) {
    if(!v||v->size<sizeof(*v))return false;
    switch(v->kind) {
        case NORTHSTAR_UI_VALUE_STRING: return check(v->string);
        case NORTHSTAR_UI_VALUE_BOOL: return v->boolean<2;
        case NORTHSTAR_UI_VALUE_NUMBER: return std::isfinite(v->number);
        case NORTHSTAR_UI_VALUE_COLOR_RGBA8: return true;
        default:return false;
    }
}
struct Property {uint32_t kind;std::string string;double number;uint32_t color;bool boolean;};
Property from(const NorthStarUIValue& v){return {v.kind,v.kind==NORTHSTAR_UI_VALUE_STRING?copy(v.string):std::string{},v.number,v.rgba8,v.boolean!=0};}
std::string json_escape(const std::string& s) {
    std::string out="\"";
    for(unsigned char c:s) {
        if(c=='"'||c=='\\'){out+='\\';out+=char(c);}
        else if(c=='\n')out+="\\n";
        else if(c=='\r')out+="\\r";
        else if(c=='\t')out+="\\t";
        else if(c<32){char t[8];std::snprintf(t,sizeof(t),"\\u%04x",unsigned(c));out+=t;}
        else out+=char(c);
    }
    return out+'"';
}
std::string as_json(const Property& p) {
    switch(p.kind) {
        case NORTHSTAR_UI_VALUE_STRING: return json_escape(p.string);
        case NORTHSTAR_UI_VALUE_BOOL: return p.boolean?"true":"false";
        case NORTHSTAR_UI_VALUE_COLOR_RGBA8:return std::to_string(p.color);
        case NORTHSTAR_UI_VALUE_NUMBER: {
            char buf[64];std::snprintf(buf,sizeof(buf),"%.17g",p.number);return buf;
        }
        default:return "null";
    }
}
std::string escape_html(const std::string& s) {
    std::string out;
    for(char c:s) {
        switch(c) {
            case '&':out+="&amp;";break;
            case '<':out+="&lt;";break;
            case '>':out+="&gt;";break;
            case '"':out+="&quot;";break;
            case '\'':out+="&#39;";break;
            default:out+=c;
        }
    }
    return out;
}
std::wstring wide(const std::string& utf8){
    if(utf8.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),nullptr,0);
    if(n<=0)throw std::runtime_error("Invalid UTF-8");
    std::wstring result(size_t(n),L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),result.data(),n);
    return result;
}
cef_string_t cef_str(std::wstring& owned) {
    cef_string_t result{};
    result.str=reinterpret_cast<decltype(result.str)>(owned.data());
    result.length=owned.size();result.dtor=nullptr;
    return result;
}
std::string percent_encode(const std::string& s) {
    static const char* hex="0123456789ABCDEF";
    std::string out;
    for(unsigned char c:s) {
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
            c=='-'||c=='_'||c=='.'||c=='~')out+=char(c);
        else{out+='%';out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}
struct Node {
    uint32_t kind;
    uint64_t parent;
    std::string name;
    std::map<std::string,Property> props;
    std::string trusted_html; // HTML5 fragment; CEF-only optional ABI 5
};
struct Event {uint32_t kind;uint64_t target;std::string name;Property value;};
struct Context;
template<class T> struct Handler {
    T cef{};
    std::atomic<int> refs{1};
    Context* ctx=nullptr;
};
template<class T> Handler<T>* handler(cef_base_ref_counted_t* base) {
    return reinterpret_cast<Handler<T>*>(base);
}
template<class T> void CEF_CALLBACK add_ref(cef_base_ref_counted_t* base) {
    handler<T>(base)->refs.fetch_add(1);
}
template<class T> int CEF_CALLBACK release(cef_base_ref_counted_t* base) {
    auto* p=handler<T>(base);
    if(p->refs.fetch_sub(1)==1){delete p;return 1;}
    return 0;
}
template<class T> int CEF_CALLBACK one_ref(cef_base_ref_counted_t* base) {
    return handler<T>(base)->refs.load()==1;
}
template<class T> int CEF_CALLBACK at_least_one_ref(cef_base_ref_counted_t* base) {
    return handler<T>(base)->refs.load()>=1;
}
template<class T> Handler<T>* make_handler(Context* c) {
    auto* h=new Handler<T>();
    h->ctx=c;h->cef.base.size=sizeof(T);
    h->cef.base.add_ref=add_ref<T>;h->cef.base.release=release<T>;
    h->cef.base.has_one_ref=one_ref<T>;
    h->cef.base.has_at_least_one_ref=at_least_one_ref<T>;
    return h;
}
template<class T> void drop(T* ptr) {if(ptr)ptr->base.release(&ptr->base);}
struct Api {
    HMODULE dll=nullptr;
    decltype(&cef_api_hash) api_hash=nullptr;
    decltype(&cef_initialize) initialize=nullptr;
    decltype(&cef_shutdown) shutdown=nullptr;
    decltype(&cef_do_message_loop_work) pump=nullptr;
    decltype(&cef_browser_host_create_browser) create=nullptr;
    decltype(&cef_string_userfree_utf16_free) free_string=nullptr;
};
struct Context {
    std::map<uint64_t,Node> nodes;
    std::deque<Event> events;
    uint64_t next=1, focused=0;
    // Changes only when Chromium paints or the backing surface is invalidated.
    uint64_t frame_serial=1;
    uint32_t width=640,height=360;
    float dpi=1.0f;
    bool dirty=true,style_dirty=true,ready=false,pumping=false,closed=false;
    bool bridge_installed=false;
    std::string trusted_css;
    bool browser_pending=false,resize_pending=false;
    int pixel_w=0,pixel_h=0,mouse_x=0,mouse_y=0;
    // Straight-alpha RGBA8 converted only when Chromium paints.
    // Repeated engine compositor reads are row copies, not per-pixel math.
    std::vector<uint8_t> rgba;
    std::vector<uint8_t> view_rgba, popup_rgba;
    cef_rect_t popup_rect{};
    int popup_w=0, popup_h=0;
    bool popup_visible=false;
    cef_browser_t* browser=nullptr;
    Handler<cef_client_t>* client=nullptr;
    Handler<cef_render_handler_t>* render=nullptr;
    Handler<cef_life_span_handler_t>* life=nullptr;
    Handler<cef_load_handler_t>* load=nullptr;
    Handler<cef_display_handler_t>* display=nullptr;
    NorthStarUIEventCallback callback=nullptr;
    void* user=nullptr;
    Api api;
};
// cef_initialize/cef_shutdown and the browser-process handlers are unique
// to the host process. Independent OSR browsers own their own Context/client.
struct Runtime {
    Api api;
    Handler<cef_app_t>* app=nullptr;
    Handler<cef_browser_process_handler_t>* browser_process=nullptr;
    std::size_t active_contexts=0;
    DWORD ui_thread=0;
    bool initialized=false,ready=false,ever_shutdown=false;
    // Retain minimal closed contexts until CefShutdown has drained all
    // asynchronous tasks which may still hold CEF callback pointers.
    std::vector<std::unique_ptr<Context>> retired;
};
Runtime runtime;
void lifecycle_trace(char const* stage,void const* context=nullptr) {
    if(!GetEnvironmentVariableW(L"NORTHSTARCPP_CEF_TRACE_LIFECYCLE",
                                nullptr,0))return;
    std::fprintf(stderr,"CEF-LIFE %s ctx=%p active=%zu ready=%d\n",
        stage,context,runtime.active_contexts,int(runtime.ready));
    std::fflush(stderr);
}
fs::path module_dir() {
    HMODULE module=GetModuleHandleW(L"ui_cef.dll");
    wchar_t buf[32768]{};
    if(!module||!GetModuleFileNameW(module,buf,32768))return {};
    return fs::path(buf).parent_path();
}
cef_render_handler_t* CEF_CALLBACK get_render(cef_client_t* self) {
    auto* ctx=reinterpret_cast<Handler<cef_client_t>*>(self)->ctx;
    if(!ctx||!ctx->render)return nullptr;
    ctx->render->cef.base.add_ref(&ctx->render->cef.base);
    return &ctx->render->cef;
}
cef_life_span_handler_t* CEF_CALLBACK get_life(cef_client_t* self) {
    auto* ctx=reinterpret_cast<Handler<cef_client_t>*>(self)->ctx;
    if(!ctx||!ctx->life)return nullptr;
    ctx->life->cef.base.add_ref(&ctx->life->cef.base);
    return &ctx->life->cef;
}
cef_load_handler_t* CEF_CALLBACK get_load(cef_client_t* self) {
    auto* ctx=reinterpret_cast<Handler<cef_client_t>*>(self)->ctx;
    if(!ctx||!ctx->load)return nullptr;
    ctx->load->cef.base.add_ref(&ctx->load->cef.base);
    return &ctx->load->cef;
}
cef_browser_process_handler_t* CEF_CALLBACK get_browser_process(cef_app_t*) {
    if(!runtime.browser_process)return nullptr;
    auto* p=&runtime.browser_process->cef;
    p->base.add_ref(&p->base);
    return p;
}
void CEF_CALLBACK cef_context_initialized(cef_browser_process_handler_t*) {
    runtime.ready=true;
}
std::string utf8_userfree(Context& ctx,cef_string_userfree_t value) {
    if(!value)return {};
    std::wstring s(reinterpret_cast<const wchar_t*>(value->str),value->length);
    ctx.api.free_string(value);
    if(s.empty())return {};
    const int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    if(n<=0)return {};
    std::string out(n,'\0');
    WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),out.data(),n,nullptr,nullptr);
    return out;
}
int CEF_CALLBACK on_message(cef_client_t* self,cef_browser_t*,cef_frame_t* frame,
    cef_process_id_t source,cef_process_message_t* msg) {
    try {
        auto* ctx=reinterpret_cast<Handler<cef_client_t>*>(self)->ctx;
        if(!ctx||ctx->closed||source!=PID_RENDERER||
           !frame||!frame->is_main(frame)||!msg)return 0;
        auto msgname=utf8_userfree(*ctx,msg->get_name(msg));
        if(msgname!="northstar.ui.event")return 0;
        auto* args=msg->get_argument_list(msg);
        if(!args)return 1;
        struct Scope {cef_list_value_t* v;~Scope(){v->base.release(&v->base);}} scope{args};
        if(args->get_size(args)!=4||ctx->events.size()>=4096)return 1;
        const int kind=args->get_int(args,0);
        auto target_text=utf8_userfree(*ctx,args->get_string(args,1));
        auto action=utf8_userfree(*ctx,args->get_string(args,2));
        auto value=utf8_userfree(*ctx,args->get_string(args,3));
        if(target_text.empty()||target_text.size()>20||action.size()>128||value.size()>65536)return 1;
        if(kind<NORTHSTAR_UI_EVENT_CLICK||kind>NORTHSTAR_UI_EVENT_BLUR)return 1;
        size_t parsed=0;
        const uint64_t target=std::stoull(target_text,&parsed);
        if(parsed!=target_text.size()||!ctx->nodes.count(target))return 1;
        if(kind==NORTHSTAR_UI_EVENT_FOCUS)ctx->focused=target;
        if(kind==NORTHSTAR_UI_EVENT_BLUR&&ctx->focused==target)ctx->focused=0;
        if(kind==NORTHSTAR_UI_EVENT_CHANGE) {
            // DOM owns current text while editing. Mirror it into the
            // authoritative provider model so subsequent structural reloads
            // do not revert typed input to its original default.
            auto node=ctx->nodes.find(target);
            if(node!=ctx->nodes.end() && node->second.kind==NORTHSTAR_UI_INPUT)
                node->second.props["value"]={
                    NORTHSTAR_UI_VALUE_STRING,value,0,0,false};
        }
        if(GetEnvironmentVariableW(L"NORTHSTARCPP_CEF_TRACE_LIFECYCLE",nullptr,0))
            std::fprintf(stderr,"CEF-INPUT IPC kind=%d target=%llu action=%s value=%.240s\n",
                 kind,static_cast<unsigned long long>(target),action.c_str(),value.c_str());
        ctx->events.push_back({uint32_t(kind),target,action,
            {NORTHSTAR_UI_VALUE_STRING,std::move(value),0,0,false}});
        return 1;
    }catch(...){return 1;}
}
void CEF_CALLBACK get_view_rect(cef_render_handler_t* self,cef_browser_t*,cef_rect_t* rect) {
    auto* ctx=reinterpret_cast<Handler<cef_render_handler_t>*>(self)->ctx;
    if(!ctx||!rect)return;
    rect->x=0;rect->y=0;rect->width=int(ctx->width);rect->height=int(ctx->height);
}
void composite_popup(Context& ctx) {
    ctx.rgba=ctx.view_rgba;
    if(!ctx.popup_visible || ctx.popup_rgba.empty() ||
       ctx.popup_w<1 || ctx.popup_h<1 || ctx.pixel_w<1 || ctx.pixel_h<1)
        return;
    const int64_t left=ctx.popup_rect.x, top=ctx.popup_rect.y;
    for(int y=0;y<ctx.popup_h;++y) {
        const int64_t yy=top+y;
        if(yy<0||yy>=ctx.pixel_h)continue;
        for(int x=0;x<ctx.popup_w;++x) {
            const int64_t xx=left+x;
            if(xx<0||xx>=ctx.pixel_w)continue;
            const auto src=(std::size_t(y)*ctx.popup_w+x)*4u;
            const auto dst=(std::size_t(yy)*ctx.pixel_w+std::size_t(xx))*4u;
            const unsigned a=ctx.popup_rgba[src+3];
            if(!a)continue;
            const unsigned b=ctx.rgba[dst+3];
            const unsigned outA=a+(b*(255u-a)+127u)/255u;
            for(unsigned channel=0;channel<3;++channel) {
                const unsigned premul=unsigned(ctx.popup_rgba[src+channel])*a*255u+
                                     unsigned(ctx.rgba[dst+channel])*b*(255u-a);
                ctx.rgba[dst+channel]=static_cast<uint8_t>(
                    std::min(255u,(premul+outA*127u)/(outA*255u)));
            }
            ctx.rgba[dst+3]=static_cast<uint8_t>(outA);
        }
    }
}
void CEF_CALLBACK on_popup_show(cef_render_handler_t* self,cef_browser_t*,int show) {
    auto* ctx=reinterpret_cast<Handler<cef_render_handler_t>*>(self)->ctx;
    if(!ctx||ctx->closed)return;
    ctx->popup_visible=show!=0;
    ctx->popup_rgba.clear();
    ctx->popup_w=ctx->popup_h=0;
    composite_popup(*ctx);
    if(++ctx->frame_serial==0)ctx->frame_serial=1;
}
void CEF_CALLBACK on_popup_size(cef_render_handler_t* self,cef_browser_t*,
                                const cef_rect_t* rect) {
    auto* ctx=reinterpret_cast<Handler<cef_render_handler_t>*>(self)->ctx;
    if(!ctx||ctx->closed||!rect)return;
    ctx->popup_rect=*rect;
    ctx->popup_rgba.clear();
    ctx->popup_w=ctx->popup_h=0;
    composite_popup(*ctx);
    if(++ctx->frame_serial==0)ctx->frame_serial=1;
}
void CEF_CALLBACK on_paint(cef_render_handler_t* self,cef_browser_t*,
    cef_paint_element_type_t type,size_t,const cef_rect_t*,
    const void* pixels,int width,int height) {
    auto* ctx=reinterpret_cast<Handler<cef_render_handler_t>*>(self)->ctx;
    if(!ctx||ctx->closed||(type!=PET_VIEW&&type!=PET_POPUP)||
       !pixels||width<1||height<1||
       width>8192||height>8192)return;
    const auto bytes=size_t(width)*size_t(height)*4u;
    const auto* src=static_cast<const uint8_t*>(pixels);
    auto& frame=type==PET_POPUP?ctx->popup_rgba:ctx->view_rgba;
    frame.resize(bytes);
    for(std::size_t i=0;i<bytes;i+=4) {
        auto const alpha=unsigned(src[i+3]);
        auto* dst=frame.data()+i;
        dst[3]=static_cast<uint8_t>(alpha);
        if(!alpha) {dst[0]=dst[1]=dst[2]=0;continue;}
        // CEF OSR provides premultiplied BGRA; the engine.ui raster
        // extension consumes straight-alpha RGBA8.
        for(unsigned channel=0;channel<3;++channel) {
            auto const premul=unsigned(src[i+(channel==0?2:channel==2?0:1)]);
            dst[channel]=static_cast<uint8_t>(
                std::min(255u,(premul*255u+alpha/2u)/alpha));
        }
    }
    if(type==PET_VIEW) {ctx->pixel_w=width;ctx->pixel_h=height;}
    else {ctx->popup_w=width;ctx->popup_h=height;}
    composite_popup(*ctx);
    if(++ctx->frame_serial==0)ctx->frame_serial=1;
    if(GetEnvironmentVariableW(L"NORTHSTARCPP_CEF_TRACE_LIFECYCLE",nullptr,0))
        std::fprintf(stderr,"CEF-INPUT painted=%dx%d serial=%llu\n",
          width,height,static_cast<unsigned long long>(ctx->frame_serial));
}
void CEF_CALLBACK after_created(cef_life_span_handler_t* self,cef_browser_t* browser) {
    auto* ctx=reinterpret_cast<Handler<cef_life_span_handler_t>*>(self)->ctx;
    if(ctx && browser && !ctx->browser){
        browser->base.add_ref(&browser->base);
        ctx->browser=browser;
    }
}
void CEF_CALLBACK before_close(cef_life_span_handler_t* self,cef_browser_t*) {
    auto* ctx=reinterpret_cast<Handler<cef_life_span_handler_t>*>(self)->ctx;
    if(ctx)ctx->closed=true;
}
void CEF_CALLBACK load_end(cef_load_handler_t* self,cef_browser_t*,
                           cef_frame_t*,int) {
    auto* ctx=reinterpret_cast<Handler<cef_load_handler_t>*>(self)->ctx;
    if(ctx){ctx->ready=true;ctx->dirty=true;ctx->style_dirty=true;ctx->bridge_installed=false;}
}
const Property* prop(const Node& n,const char* name){
    auto it=n.props.find(name);return it==n.props.end()?nullptr:&it->second;
}
void css_px(std::string& css,const Node& n,const char* key,const char* name){
    const auto* v=prop(n,key);
    if(v&&v->kind==NORTHSTAR_UI_VALUE_NUMBER&&v->number>=0&&v->number<=8192){
        char buf[80];
        std::snprintf(buf,sizeof(buf),"%s:%.3fpx;",name,v->number);
        css+=buf;
    }
}
void css_color(std::string& css,const Node& n,const char* key,const char* name){
    const auto* v=prop(n,key);
    if(v&&v->kind==NORTHSTAR_UI_VALUE_COLOR_RGBA8){
        char buf[100];
        std::snprintf(buf,sizeof(buf),"%s:rgba(%u,%u,%u,%.4f);",name,
            (v->color>>24)&255,(v->color>>16)&255,(v->color>>8)&255,
            (v->color&255)/255.0);
        css+=buf;
    }
}
void append_node(Context& ctx,uint64_t id,std::string& html,int depth){
    if(depth>64||html.size()>1000000)return;
    const auto it=ctx.nodes.find(id);if(it==ctx.nodes.end())return;
    const auto& n=it->second;
    const char* tag=n.kind==NORTHSTAR_UI_BUTTON?"button":
        n.kind==NORTHSTAR_UI_INPUT?"input":
        n.kind==NORTHSTAR_UI_TEXT?"span":"div";
    std::string css="box-sizing:border-box;";
    if(n.kind==NORTHSTAR_UI_PANEL||n.kind==NORTHSTAR_UI_ROOT){
        css+="position:relative;display:flex;flex-direction:column;";
        if(n.kind==NORTHSTAR_UI_ROOT)css+="width:100%;height:100%;";
        const auto* layout=prop(n,"layout");
        if(layout&&layout->kind==NORTHSTAR_UI_VALUE_STRING){
            if(layout->string=="row")css+="flex-direction:row;";
            if(layout->string=="grid")css+="display:grid;";
        }
    }
    css_px(css,n,"width","width");css_px(css,n,"height","height");
    css_px(css,n,"x","left");css_px(css,n,"y","top");
    css_px(css,n,"padding","padding");css_px(css,n,"gap","gap");
    css_px(css,n,"font_size","font-size");
    css_color(css,n,"background","background-color");
    css_color(css,n,"color","color");
    if(prop(n,"x")||prop(n,"y"))css+="position:absolute;";
    html+="<";html+=tag;html+=" data-nsid=\""+std::to_string(id)+"\"";
    html+=" id=\""+escape_html(n.name)+"\"";
    if(const auto* classes=prop(n,"class");
       classes&&classes->kind==NORTHSTAR_UI_VALUE_STRING)
        html+=" class=\""+escape_html(classes->string)+"\"";
    if(const auto* inline_css=prop(n,"css");
       inline_css&&inline_css->kind==NORTHSTAR_UI_VALUE_STRING)
        css+=inline_css->string;
    html+=" style=\""+escape_html(css)+"\"";
    const auto* text=prop(n,"text");
    if(n.kind==NORTHSTAR_UI_INPUT){
        const auto* type=prop(n,"type");
        if(type&&type->kind==NORTHSTAR_UI_VALUE_STRING) {
            static const std::vector<std::string> allowed={
                "text","password","search","email","url","tel","number",
                "date","datetime-local","month","week","time","color",
                "range","checkbox","radio","hidden","button","submit","reset"
            };
            if(std::find(allowed.begin(),allowed.end(),type->string)!=allowed.end())
                html+=" type=\""+type->string+"\"";
        }
        for(const char* key:{"name","placeholder","min","max","step",
                             "pattern","autocomplete"}) {
            const auto* attribute=prop(n,key);
            if(attribute&&attribute->kind==NORTHSTAR_UI_VALUE_STRING &&
               attribute->string.size()<=1024)
                html+=" "+std::string(key)+"=\""+
                    escape_html(attribute->string)+"\"";
        }
        for(const char* key:{"checked","disabled","required","readonly"}) {
            const auto* attribute=prop(n,key);
            if(attribute&&attribute->kind==NORTHSTAR_UI_VALUE_BOOL &&
               attribute->boolean)
                html+=" "+std::string(key);
        }

        const auto* value=prop(n,"value");
        if(!value)value=text;
        if(value&&value->kind==NORTHSTAR_UI_VALUE_STRING)
            html+=" value=\""+escape_html(value->string)+"\"";
        html+="/>";return;
    }
    html+=">";
    if(!n.trusted_html.empty()) {
        // CEF's TrustedHTML content comes from local VFS/user-owned assets,
        // never a remote URL. innerHTML does not execute <script> fragments.
        html+=n.trusted_html;
    }else {
        if(text&&text->kind==NORTHSTAR_UI_VALUE_STRING)
            html+=escape_html(text->string);
        for(const auto& [child,node]:ctx.nodes)
            if(node.parent==id)append_node(ctx,child,html,depth+1);
    }
    html+="</";html+=tag;html+=">";
}
bool execute_js(Context& ctx,std::string const& source) {
    if(!ctx.browser)return false;
    auto* frame=ctx.browser->get_main_frame(ctx.browser);
    if(!frame)return false;
    auto script=wide(source);
    std::wstring url=L"data:text/html";
    auto js=cef_str(script),origin=cef_str(url);
    frame->execute_java_script(frame,&js,&origin,0);
    drop(frame);
    return true;
}
const char* document();
void render_dom(Context& ctx) {
    if(!ctx.ready||!ctx.browser)return;
    // Install DOM bridge in Chromium main frame explicitly: CSP may block the
    // data-page inline script. Its guard prevents duplicate event listeners.
    if(!ctx.bridge_installed) {
        const std::string page=document();
        const auto begin=page.find("<script>");
        const auto end=page.find("</script>",begin);
        if(begin!=std::string::npos && end!=std::string::npos &&
           execute_js(ctx,page.substr(begin+8,end-begin-8)))
            ctx.bridge_installed=true;
    }
    if(ctx.style_dirty) {
        if(execute_js(ctx,
            "document.getElementById('northstar-custom-style').textContent="+
            json_escape(ctx.trusted_css)+";window.northstarSyncMaterials&&window.northstarSyncMaterials();"))
            ctx.style_dirty=false;
    }
    if(!ctx.dirty)return;
    std::string html;
    for(const auto& [id,node]:ctx.nodes)
        if(node.parent==0)append_node(ctx,id,html,0);
    if(execute_js(ctx,
        "document.getElementById('northstar-ui').innerHTML="+json_escape(html)+";window.northstarSyncMaterials&&window.northstarSyncMaterials();"))
        ctx.dirty=false;
    if(GetEnvironmentVariableW(L"NORTHSTARCPP_CEF_TRACE_V8",nullptr,0))
        execute_js(ctx,
            "(function(){var n=document.querySelector('#northstar-ui [data-nsid]');"
            "if(n&&typeof northstarSend==='function')"
            "northstarSend(2,n.dataset.nsid,'change','__probe_bridge__');"
            "var b=document.querySelector('[data-action=launch]');"
            "if(b){var rect=b.getBoundingClientRect();"
            "northstarSend(2,n.dataset.nsid,'change',"
            "'__probe_rect__'+JSON.stringify({x:rect.x,y:rect.y,w:rect.width,h:rect.height,"
            "target:document.elementFromPoint(115,283)?.tagName}));"
            "b.click();}"
            "})();");
}
const char* document() {
    return "<!doctype html><html><head><meta charset=\"utf-8\"/>"
           "<meta http-equiv=\"Content-Security-Policy\" "
           "content=\"default-src 'none'; connect-src 'none'; "
           "frame-src 'none'; object-src 'none'; base-uri 'none'; "
           "form-action 'none'; img-src data:; font-src data:; "
           "style-src 'unsafe-inline'; script-src 'unsafe-inline'\">"
           "<style>html,body,#northstar-ui{margin:0;width:100%;height:100%;"
           "overflow:hidden;background:transparent;}"
           "body{font-family:'Segoe UI',Arial,sans-serif;color:#e8f4ff;}"
           "button,input,select,textarea{font:inherit;border-radius:4px;}"
           "button{border:1px solid #5483ab;cursor:pointer;}"
           "button:hover{filter:brightness(1.15);}"
           "input:not([type=checkbox]):not([type=radio]):not([type=range]),"
           "select,textarea{padding:8px 12px;border:1px solid #4472a0;"
           "background:#e8f4ff;color:#16263b;}"
           "input[type=checkbox],input[type=radio],input[type=range]{"
           "accent-color:#efba46;cursor:pointer;}</style>"
           "<style id=\"northstar-custom-style\"></style>"
           "</head><body><div id=\"northstar-ui\"></div>"
           "<script>(function(){if(window.__northstarUIHandlersInstalled)return;"
           "window.__northstarUIHandlersInstalled=true;"
           "if(!window.__northstarClickBound){"
           "window.__northstarClickBound=true;"
           "document.addEventListener('click',function(e){"
           "var t=e.target.closest('[data-nsid]');"
           "if(!t||typeof northstarSend!=='function')return;"
           "var action=e.target.closest('[data-action]');"
           "northstarSend(1,String(t.dataset.nsid),'click',"
           "String(action?(action.dataset.action||''):''));"
           "},true);"
           "}"
           "function isControl(t){return t&&t.matches&&"
           "t.matches('input,select,textarea');}"
           "function formValue(t){"
           "if(!isControl(t)||t.type==='file')return '';"
           "var root=t.closest('[data-nsid]');"
           "if(t===root)return String(t.type==='checkbox'||"
           "t.type==='radio'?t.checked:t.value||'');"
           "var kind=t.tagName==='SELECT'?"
           "(t.multiple?'select-multiple':'select-one'):"
           "(t.type||t.tagName.toLowerCase());"
           "var val=t.multiple&&t.selectedOptions?"
           "Array.from(t.selectedOptions).slice(0,64).map(o=>o.value):t.value;"
           "return JSON.stringify({control:String(t.id||t.name||'').slice(0,128),"
           "name:String(t.name||'').slice(0,128),type:kind,"
           "value:val,checked:t.type==='checkbox'||t.type==='radio'?t.checked:null});"
           "}"
           "function ns(e,k,n,v){"
           "var t=e.target.closest('[data-nsid]');"
           "if(k===1){var action=e.target.closest('[data-action]');"
           "if(action)v=action.dataset.action||'';}"
           "if(t&&typeof northstarSend==='function')"
           "northstarSend(k,String(t.dataset.nsid),n,String(v||''));"
           "}"
           "var materialLayoutLast='',materialLayoutScheduled=false;"
           "function materialLayout(){materialLayoutScheduled=false;"
           "var host=document.querySelector('#northstar-ui [data-nsid]');"
           "if(!host||typeof northstarSend!=='function')return;"
           "var w=Math.max(1,window.innerWidth),h=Math.max(1,window.innerHeight);"
           "var list=[];"
           "document.querySelectorAll('[data-ns-material]').forEach(function(el){"
           "if(list.length>=12)return;"
           "var key=String(el.getAttribute('data-ns-material')||'');"
           "if(!/^[A-Za-z][A-Za-z0-9_-]{0,39}$/.test(key))return;"
           "var style=window.getComputedStyle(el);"
           "if(style.display==='none'||style.visibility==='hidden'||"
           "Number(style.opacity)<=0)return;"
           "var r=el.getBoundingClientRect();"
           "var x=Math.max(0,Math.min(w,r.left)),"
           "y=Math.max(0,Math.min(h,r.top));"
           "var right=Math.max(x,Math.min(w,r.right)),"
           "bottom=Math.max(y,Math.min(h,r.bottom));"
           "if(right-x<2||bottom-y<2)return;"
           "list.push([key,Math.round(x/w*10000)/10000,"
           "Math.round(y/h*10000)/10000,"
           "Math.round((right-x)/w*10000)/10000,"
           "Math.round((bottom-y)/h*10000)/10000]);"
           "});"
           "if(!list.length&&!materialLayoutLast)return;"
           "var data=JSON.stringify({ns_material_layout:1,regions:list});"
           "if(data!==materialLayoutLast){materialLayoutLast=data;"
           "northstarSend(2,String(host.dataset.nsid),'change',data);}"
           "}"
           "window.northstarSyncMaterials=function(){"
           "if(materialLayoutScheduled)return;materialLayoutScheduled=true;"
           "materialLayout();};"
           "window.addEventListener('resize',window.northstarSyncMaterials);"
           "document.addEventListener('scroll',window.northstarSyncMaterials,true);"
;
           "document.addEventListener('input',e=>{"
           "if(!isControl(e.target)||e.target.type==='file'||"
           "e.target.type==='checkbox'||e.target.type==='radio'||"
           "e.target.tagName==='SELECT')return;"
           "ns(e,2,'change',formValue(e.target));});"
           "document.addEventListener('change',e=>{"
           "if(isControl(e.target)&&"
           "(e.target.type==='checkbox'||e.target.type==='radio'||"
           "e.target.tagName==='SELECT'))"
           "ns(e,2,'change',formValue(e.target));});"
           "document.addEventListener('focusin',e=>ns(e,3,'focus',''));"
           "document.addEventListener('focusout',e=>ns(e,4,'blur',''));"
           "})();</script></body></html>";
}
bool launch_browser(Context& ctx) {
    if(ctx.browser_pending||ctx.browser)return true;
    cef_window_info_t window{};
    window.size=sizeof(window); // Mandatory for versioned CEF 150 window-info struct.
    window.windowless_rendering_enabled=1;
    window.runtime_style=CEF_RUNTIME_STYLE_ALLOY;
    cef_browser_settings_t settings{}; settings.size=sizeof(settings);
    settings.windowless_frame_rate=60;
    settings.background_color=0;
    std::string data_url="data:text/html;charset=utf-8,"+percent_encode(document());
    auto url=wide(data_url);
    auto cef_url=cef_str(url);
    ctx.browser_pending=ctx.api.create(&window,&ctx.client->cef,&cef_url,
                                       &settings,nullptr,nullptr)!=0;
    return ctx.browser_pending;
}
template<class Fn> Fn symbol(HMODULE dll,const char* name) {
    return reinterpret_cast<Fn>(GetProcAddress(dll,name));
}
bool load_api(Api& api,const fs::path& home) {
    // The Qt Editor executable lives outside cef_runtime. Load CEF's
    // dependencies (e.g. chrome_elf.dll) from the provider's own DLL folder,
    // not from the editor's cwd or a globally modified PATH.
    api.dll=LoadLibraryExW((home/L"libcef.dll").c_str(),nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!api.dll) {
        std::fprintf(stderr,"[NorthStarCpp CEF] libcef LoadLibraryExW failed (%lu), home=%ls\n",
                     static_cast<unsigned long>(GetLastError()),home.c_str());
        return false;
    }
    api.api_hash=symbol<decltype(api.api_hash)>(api.dll,"cef_api_hash");
    api.initialize=symbol<decltype(api.initialize)>(api.dll,"cef_initialize");
    api.shutdown=symbol<decltype(api.shutdown)>(api.dll,"cef_shutdown");
    api.pump=symbol<decltype(api.pump)>(api.dll,"cef_do_message_loop_work");
    api.create=symbol<decltype(api.create)>(api.dll,"cef_browser_host_create_browser");
    api.free_string=symbol<decltype(api.free_string)>(api.dll,"cef_string_userfree_utf16_free");
    return api.api_hash&&api.initialize&&api.shutdown&&api.pump&&api.create&&api.free_string;
}
void release_handlers(Context& ctx) {
    if(ctx.client){ctx.client->ctx=nullptr;drop(&ctx.client->cef);ctx.client=nullptr;}
    if(ctx.render){ctx.render->ctx=nullptr;drop(&ctx.render->cef);ctx.render=nullptr;}
    if(ctx.life){ctx.life->ctx=nullptr;drop(&ctx.life->cef);ctx.life=nullptr;}
    if(ctx.load){ctx.load->ctx=nullptr;drop(&ctx.load->cef);ctx.load=nullptr;}
    if(ctx.display){ctx.display->ctx=nullptr;drop(&ctx.display->cef);ctx.display=nullptr;}
}
// All CEF operations run on the first creating UI thread, not RenderThread.
bool on_ui_thread() {
    return runtime.ui_thread==0 || runtime.ui_thread==GetCurrentThreadId();
}
int32_t create_context(const NorthStarUIConfig* config,void** output) noexcept {
    return guarded([&]()->int32_t{
        if(!config||config->size<sizeof(*config)||config->flags||!output)
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid CEF configuration");
        *output=nullptr;
        if(!on_ui_thread())
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"CEF UI thread mismatch");
        if(runtime.ever_shutdown)
            return fail(NORTHSTAR_UI_BACKEND_FAILURE,
                        "CEF has shut down; cannot initialize again in this process");
        auto root=module_dir();
        if(root.empty()||!fs::exists(root/L"libcef.dll")||
           !fs::exists(root/L"northstarcpp_cef_subprocess.exe"))
            return fail(NORTHSTAR_UI_BACKEND_FAILURE,
                        "CEF DLL/subprocess not staged next to ui_cef.dll");
        if(!runtime.initialized) {
            wchar_t allowed[8]{};
            if(GetEnvironmentVariableW(
                L"NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW",allowed,8)!=1||
                allowed[0]!=L'1')
                return fail(NORTHSTAR_UI_BACKEND_FAILURE,
                            "CEF no-sandbox developer preview requires explicit opt-in");
            if(!load_api(runtime.api,root)) {
                if(runtime.api.dll)FreeLibrary(runtime.api.dll);
                runtime.api={};
                return fail(NORTHSTAR_UI_BACKEND_FAILURE,
                            "Cannot resolve required CEF C API functions");
            }
            const char* hash=runtime.api.api_hash(CEF_API_VERSION,0);
            if(!hash||std::strcmp(hash,CEF_API_HASH_PLATFORM)!=0) {
                FreeLibrary(runtime.api.dll);
                runtime.api={};
                return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF API hash mismatch");
            }
            cef_main_args_t main{};
            main.instance=GetModuleHandleW(nullptr);
            cef_settings_t settings{};settings.size=sizeof(settings);
            settings.no_sandbox=1; // Only developer preview; guarded above.
            settings.windowless_rendering_enabled=1;
            settings.background_color=0;
            std::wstring subprocess=(root/L"northstarcpp_cef_subprocess.exe").wstring();
            std::wstring resources=root.wstring(),locales=(root/L"locales").wstring();
            settings.browser_subprocess_path=cef_str(subprocess);
            settings.resources_dir_path=cef_str(resources);
            settings.locales_dir_path=cef_str(locales);
            // CEF 120+ requires a product-specific profile root. The default
            // shared CEF path can activate Chromium process-singleton logic.
            std::error_code profile_error;
            auto profile_root=root/L"cef_user_data";
            fs::create_directories(profile_root,profile_error);
            if(profile_error) {
                FreeLibrary(runtime.api.dll);runtime.api={};
                return fail(NORTHSTAR_UI_BACKEND_FAILURE,
                            "Cannot create CEF application profile directory");
            }
            std::wstring profile=profile_root.wstring();
            settings.root_cache_path=cef_str(profile);
            runtime.app=make_handler<cef_app_t>(nullptr);
            runtime.browser_process=make_handler<cef_browser_process_handler_t>(nullptr);
            runtime.app->cef.get_browser_process_handler=get_browser_process;
            runtime.browser_process->cef.on_context_initialized=cef_context_initialized;
            if(!runtime.api.initialize(&main,&settings,&runtime.app->cef,nullptr)) {
                drop(&runtime.app->cef);runtime.app=nullptr;
                drop(&runtime.browser_process->cef);runtime.browser_process=nullptr;
                FreeLibrary(runtime.api.dll);runtime.api={};
                return fail(NORTHSTAR_UI_BACKEND_FAILURE,"cef_initialize failed");
            }
            // CefShutdown may drop the CEF-owned reference before returning.
            // Preserve a dedicated provider reference until post-shutdown
            // cleanup, or dereferencing this handler is a use-after-free.
            runtime.app->cef.base.add_ref(&runtime.app->cef.base);
            runtime.browser_process->cef.base.add_ref(
                &runtime.browser_process->cef.base);
            // CEF is process-lifetime infrastructure. Once initialized,
            // callbacks may arrive during Chromium's final thread teardown,
            // after the host Module has requested FreeLibrary(ui_cef.dll).
            // Pin this provider until process exit to keep callback code mapped.
            HMODULE pinned=nullptr;
            if(!GetModuleHandleExW(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|
                    GET_MODULE_HANDLE_EX_FLAG_PIN,
                    reinterpret_cast<LPCWSTR>(&create_context),&pinned))
                lifecycle_trace("WARNING provider DLL pin failed");
            runtime.initialized=true;
            runtime.ui_thread=GetCurrentThreadId();
            runtime.api.pump();
        }
        auto ctx=std::make_unique<Context>();
        ctx->api=runtime.api;
        ctx->client=make_handler<cef_client_t>(ctx.get());
        ctx->render=make_handler<cef_render_handler_t>(ctx.get());
        ctx->life=make_handler<cef_life_span_handler_t>(ctx.get());
        ctx->load=make_handler<cef_load_handler_t>(ctx.get());
        ctx->client->cef.get_render_handler=get_render;
        ctx->client->cef.get_life_span_handler=get_life;
        ctx->client->cef.get_load_handler=get_load;
        ctx->client->cef.on_process_message_received=on_message;
        ctx->render->cef.get_view_rect=get_view_rect;
        ctx->render->cef.on_paint=on_paint;
        ctx->render->cef.on_popup_show=on_popup_show;
        ctx->render->cef.on_popup_size=on_popup_size;
        ctx->life->cef.on_after_created=after_created;
        ctx->life->cef.on_before_close=before_close;
        ctx->load->cef.on_load_end=load_end;
        ++runtime.active_contexts;
        *output=ctx.release();
        return NORTHSTAR_UI_OK;
    });
}
int32_t destroy_context(void* raw) noexcept {
    return guarded([&]()->int32_t{
        if(!raw)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Null CEF context");
        if(!on_ui_thread())
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"CEF UI thread mismatch");
        auto* ctx=static_cast<Context*>(raw);
        lifecycle_trace("destroy start",ctx);
        if(ctx->pumping)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Reentrant destroy");
        // A pending asynchronous CreateBrowser must not outlive its Context.
        for(unsigned i=0;i<4000 && ctx->browser_pending && !ctx->browser;++i) {
            ctx->api.pump();
            Sleep(1);
        }
        if(ctx->browser_pending&&!ctx->browser)
            return fail(NORTHSTAR_UI_BACKEND_FAILURE,
                        "CEF browser creation pending; context retained");
        if(ctx->browser&&!ctx->closed) {
            auto* host=ctx->browser->get_host(ctx->browser);
            if(host){host->close_browser(host,1);drop(host);}
            for(unsigned i=0;i<4000&&!ctx->closed;++i) {
                ctx->api.pump();
                Sleep(1);
            }
            if(!ctx->closed)
                return fail(NORTHSTAR_UI_BACKEND_FAILURE,
                            "CEF browser did not close; context retained");
        }
        lifecycle_trace("before browser drop",ctx);
        drop(ctx->browser);ctx->browser=nullptr;
        // CEF can still have already-queued OnPaint / process-message tasks.
        // Destroying the callback owner now may trigger a late use-after-free.
        ctx->callback=nullptr;
        ctx->user=nullptr;
        ctx->nodes.clear();
        ctx->events.clear();
        ctx->rgba.clear();
        ctx->rgba.shrink_to_fit();
        ctx->view_rgba.clear();ctx->view_rgba.shrink_to_fit();
        ctx->popup_rgba.clear();ctx->popup_rgba.shrink_to_fit();
        ctx->pixel_w=ctx->pixel_h=0;
        runtime.retired.emplace_back(ctx);
        lifecycle_trace("context retired",ctx);
        if(runtime.active_contexts)--runtime.active_contexts;
        if(runtime.active_contexts==0 && runtime.initialized) {
            // CEF cannot be reinitialized after Shutdown in this process.
            // Last context owns final process-wide shutdown, never an earlier one.
            lifecycle_trace("before CefShutdown");
            runtime.api.shutdown();
            lifecycle_trace("after CefShutdown");
            // CEF no longer invokes browser callbacks after shutdown returns.
            for(auto& old:runtime.retired)release_handlers(*old);
            runtime.retired.clear();
            lifecycle_trace("retired contexts finalized");
            if(runtime.app) {
                lifecycle_trace("before drop app");
                runtime.app->ctx=nullptr;
                drop(&runtime.app->cef);
                lifecycle_trace("after drop app");
                runtime.app=nullptr;
            }
            if(runtime.browser_process) {
                lifecycle_trace("before drop browser_process");
                runtime.browser_process->ctx=nullptr;
                drop(&runtime.browser_process->cef);
                lifecycle_trace("after drop browser_process");
                runtime.browser_process=nullptr;
            }
            // libcef.dll is intentionally not unloaded here. Like the CEF
            // application itself it is a process-lifetime dependency; Windows
            // releases it on process exit. Unloading it inside module teardown
            // can race with Chromium worker-thread exit.
            lifecycle_trace("libcef.dll retained through process exit");
            runtime.api={};
            runtime.ready=false;
            runtime.initialized=false;
            runtime.ever_shutdown=true;
        }
        return NORTHSTAR_UI_OK;
    });
}
int32_t create_element(void* raw,const NorthStarUIElement* el,NorthStarUIHandle* out) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!el||!out||el->size<sizeof(*el)||!check(el->name)||
           !el->name.length||el->flags||el->reserved||
           (el->kind<NORTHSTAR_UI_ROOT||
            (el->kind>NORTHSTAR_UI_INPUT&&el->kind!=NORTHSTAR_UI_CUSTOM)))
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid element");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Reentrant mutation");
        *out=0;
        if((el->kind==NORTHSTAR_UI_ROOT)!=(el->parent==0))
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Root/parent mismatch");
        if(el->parent&&!ctx.nodes.count(el->parent))
            return fail(NORTHSTAR_UI_NOT_FOUND,"Parent missing");
        if(ctx.next==UINT64_MAX||ctx.nodes.size()>4096)
            return fail(NORTHSTAR_UI_BACKEND_FAILURE,"Element limit reached");
        const auto id=ctx.next++;
        ctx.nodes.emplace(id,Node{el->kind,el->parent,copy(el->name),{}});
        *out=id;ctx.dirty=true;
        return NORTHSTAR_UI_OK;
    });
}
int32_t destroy_element(void* raw,NorthStarUIHandle handle) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!handle)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid element handle");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Reentrant mutation");
        if(!ctx.nodes.count(handle))return fail(NORTHSTAR_UI_NOT_FOUND,"Element missing");
        std::vector<uint64_t> ids{handle};
        for(size_t i=0;i<ids.size();++i)
            for(const auto& [candidate,node]:ctx.nodes)
                if(node.parent==ids[i])ids.push_back(candidate);
        for(auto id:ids)ctx.nodes.erase(id);
        ctx.events.erase(std::remove_if(ctx.events.begin(),ctx.events.end(),
            [&](const Event& e){return std::find(ids.begin(),ids.end(),e.target)!=ids.end();}),ctx.events.end());
        if(!ctx.nodes.count(ctx.focused))ctx.focused=0;
        if(ctx.nodes.empty()) {
            ctx.trusted_css.clear();
            ctx.style_dirty=true;
        }
        ctx.dirty=true;
        return NORTHSTAR_UI_OK;
    });
}
int32_t set_markup(void* raw,NorthStarUIHandle panel,NorthStarUIString html) noexcept;
int32_t set_stylesheet(void* raw,NorthStarUIString css) noexcept;
int32_t set_property(void* raw,NorthStarUIHandle handle,
                     NorthStarUIString key,const NorthStarUIValue* input) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!handle||!check(key)||!key.length||!value_ok(input))
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid property");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Reentrant mutation");
        auto it=ctx.nodes.find(handle);
        if(it==ctx.nodes.end())return fail(NORTHSTAR_UI_NOT_FOUND,"Element missing");
        auto const property_name=copy(key);
        // NUI and JavaScript document props share the canonical HTML ABI 5
        // implementation; never store duplicate megabyte HTML strings.
        if(property_name=="html") {
            if(input->kind!=NORTHSTAR_UI_VALUE_STRING)
                return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"HTML must be a string");
            return set_markup(raw,handle,input->string);
        }
        if(property_name=="stylesheet") {
            if(input->kind!=NORTHSTAR_UI_VALUE_STRING)
                return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"CSS must be a string");
            return set_stylesheet(raw,input->string);
        }
        it->second.props[property_name]=from(*input);
        // GPU-only shader references are not HTML DOM properties. The CEF
        // browser retains focus, selection and input state during a switch.
        if(property_name=="ui_shader_spirv" ||
           property_name=="ui_shader_hlsl" ||
           property_name=="ui_shader_materials")
            return NORTHSTAR_UI_OK;
        // Text-only changes should not replace the whole DOM tree.
        // Replacing innerHTML on each update drops input focus/caret and
        // forces unnecessary layout/repaint work in Chromium.
        if(ctx.ready && !ctx.dirty &&
           input->kind==NORTHSTAR_UI_VALUE_STRING &&
           ((property_name=="text" && it->second.kind!=NORTHSTAR_UI_INPUT) ||
            (property_name=="value" && it->second.kind==NORTHSTAR_UI_INPUT))) {
            auto const& contents=it->second.props[property_name].string;
            const std::string code=
                "(()=>{const n=document.querySelector('[data-nsid=\""+
                std::to_string(handle)+"\"]');if(n)n."+
                (property_name=="value"?"value":"textContent")+"="+
                json_escape(contents)+";})();";
            if(execute_js(ctx,code))return NORTHSTAR_UI_OK;
        }
        ctx.dirty=true;
        return NORTHSTAR_UI_OK;
    });
}
// The optional HTML/CSS ABI operates on exactly the same context and
// element ownership model as the C++ native UI provider.
int32_t set_markup(void* raw,NorthStarUIHandle panel,NorthStarUIString html) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!panel||!check(html)||html.length>262144)
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid trusted HTML fragment");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping||ctx.closed||!on_ui_thread())
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"CEF HTML call on wrong thread");
        auto it=ctx.nodes.find(panel);
        if(it==ctx.nodes.end())return fail(NORTHSTAR_UI_NOT_FOUND,"HTML panel missing");
        if(it->second.kind!=NORTHSTAR_UI_PANEL&&it->second.kind!=NORTHSTAR_UI_ROOT)
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"HTML requires a panel/root");
        auto fragment=copy(html);
        (void)wide(fragment); // reject invalid UTF-8 before storing DOM source
        it->second.trusted_html=std::move(fragment);
        ctx.dirty=true;
        return NORTHSTAR_UI_OK;
    });
}
int32_t set_stylesheet(void* raw,NorthStarUIString css) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!check(css)||css.length>131072)
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid trusted CSS stylesheet");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping||ctx.closed||!on_ui_thread())
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"CEF CSS call on wrong thread");
        auto stylesheet=copy(css);
        (void)wide(stylesheet);
        if(ctx.trusted_css!=stylesheet){
            ctx.trusted_css=std::move(stylesheet);
            ctx.style_dirty=true; // CSS-only hot reload leaves input focus intact
        }
        return NORTHSTAR_UI_OK;
    });
}
int32_t get_property_json(void* raw,NorthStarUIHandle handle,NorthStarUIString key,
                          char* buffer,uint64_t capacity,uint64_t* required) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!handle||!check(key)||!key.length||!required||(!buffer&&capacity))
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid property query");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Reentrant read");
        auto it=ctx.nodes.find(handle);
        if(it==ctx.nodes.end())return fail(NORTHSTAR_UI_NOT_FOUND,"Element missing");
        auto prop=it->second.props.find(copy(key));
        if(prop==it->second.props.end())return fail(NORTHSTAR_UI_NOT_FOUND,"Property missing");
        const auto value=as_json(prop->second);
        *required=value.size()+1;
        if(!buffer&&capacity==0)return NORTHSTAR_UI_OK;
        if(capacity<*required)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Property buffer too small");
        std::memcpy(buffer,value.c_str(),size_t(*required));
        return NORTHSTAR_UI_OK;
    });
}
int32_t set_callback(void* raw,NorthStarUIEventCallback cb,void* user) noexcept {
    if(!raw)return NORTHSTAR_UI_INVALID_ARGUMENT;
    auto& ctx=*static_cast<Context*>(raw);
    if(ctx.pumping)return NORTHSTAR_UI_INVALID_ARGUMENT;
    ctx.callback=cb;ctx.user=user;return NORTHSTAR_UI_OK;
}
int32_t dispatch_event(void* raw,const NorthStarUIEvent* e) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!e||e->size<sizeof(*e)||!check(e->name)||!value_ok(&e->value)||
           (e->kind<NORTHSTAR_UI_EVENT_CLICK||
            (e->kind>NORTHSTAR_UI_EVENT_POINTER&&e->kind!=NORTHSTAR_UI_EVENT_CUSTOM)))
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid event");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Reentrant event");
        if(!ctx.nodes.count(e->target))return fail(NORTHSTAR_UI_NOT_FOUND,"Event target missing");
        if(ctx.events.size()>=4096)return fail(NORTHSTAR_UI_BACKEND_FAILURE,"Event queue full");
        ctx.events.push_back({e->kind,e->target,copy(e->name),from(e->value)});
        return NORTHSTAR_UI_OK;
    });
}
int32_t pump_events(void* raw) noexcept {
    return guarded([&]()->int32_t{
        if(!raw)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Null context");
        auto& ctx=*static_cast<Context*>(raw);
        if(!on_ui_thread())return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"CEF UI thread mismatch");
        // CefDoMessageLoopWork can dispatch nested Win32 messages, including
        // the host's per-frame UI update. Never enter Chromium's message loop
        // recursively: defer the inner pump to the next engine frame. The
        // outer pump remains responsible for delivering queued events.
        if(ctx.pumping)return NORTHSTAR_UI_OK;
        ctx.pumping=true;
        struct Reset{bool& b;~Reset(){b=false;}} reset{ctx.pumping};
        ctx.api.pump();
        if(runtime.ready&&!ctx.browser_pending&&!ctx.browser){
            if(!launch_browser(ctx))return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF browser creation failed after init");
        }
        ctx.api.pump();
        if(ctx.resize_pending && ctx.browser) {
            auto* host=ctx.browser->get_host(ctx.browser);
            if(host) {
                ctx.resize_pending=false;
                host->was_resized(host);
                drop(host);
            }
        }
        render_dom(ctx);
        while(!ctx.events.empty()){
            auto ev=std::move(ctx.events.front());ctx.events.pop_front();
            if(!ctx.callback)continue;
            NorthStarUIEvent output{};
            output.size=sizeof(output);output.kind=ev.kind;output.target=ev.target;
            output.name={ev.name.data(),static_cast<uint64_t>(ev.name.size())};
            output.value.size=sizeof(output.value);
            output.value.kind=ev.value.kind;
            output.value.number=ev.value.number;
            output.value.rgba8=ev.value.color;output.value.boolean=ev.value.boolean;
            output.value.string={ev.value.string.data(),static_cast<uint64_t>(ev.value.string.size())};
            ctx.callback(ctx.user,&output);
        }
        return NORTHSTAR_UI_OK;
    });
}
int32_t resize(void* raw,uint32_t width,uint32_t height,float dpi) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!width||!height||width>8192||height>8192||
           !std::isfinite(dpi)||dpi<=0)
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid resize");
        auto& ctx=*static_cast<Context*>(raw);
        bool const changed=ctx.width!=width||ctx.height!=height||ctx.dpi!=dpi;
        if(!changed)return NORTHSTAR_UI_OK;
        ctx.width=width;ctx.height=height;ctx.dpi=dpi;
        ctx.rgba.clear();ctx.pixel_w=ctx.pixel_h=0;
        if(++ctx.frame_serial==0)ctx.frame_serial=1;
        if(ctx.pumping){
            ctx.resize_pending=true;
            return NORTHSTAR_UI_OK;
        }
        if(ctx.browser){
            auto* host=ctx.browser->get_host(ctx.browser);
            if(host){host->was_resized(host);drop(host);}
        }
        return NORTHSTAR_UI_OK;
    });
}
int32_t render(void* raw,NorthStarUITexture* output) noexcept {
    if(!raw||!output||output->size<sizeof(*output))return NORTHSTAR_UI_INVALID_ARGUMENT;
    auto& ctx=*static_cast<Context*>(raw);
    *output={sizeof(*output),0,0,ctx.width,ctx.height,0};
    return NORTHSTAR_UI_UNSUPPORTED; // No GPU texture export in this C API preview.
}
int32_t draw_rgba(void* raw,uint8_t* pixels,uint32_t stride,uint32_t width,uint32_t height) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!pixels||!width||!height||width>8192||height>8192||
           uint64_t(stride)<uint64_t(width)*4u)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid raster buffer");
        const auto& ctx=*static_cast<Context*>(raw);
        for(uint32_t y=0;y<height;++y)
            std::memset(pixels+size_t(y)*stride,0,size_t(width)*4u);
        if(ctx.pixel_w<1||ctx.pixel_h<1)return NORTHSTAR_UI_OK;
        const auto w=std::min(width,uint32_t(ctx.pixel_w));
        const auto h=std::min(height,uint32_t(ctx.pixel_h));
        for(uint32_t y=0;y<h;++y)
            std::memcpy(pixels+std::size_t(y)*stride,
                        ctx.rgba.data()+std::size_t(y)*ctx.pixel_w*4u,
                        std::size_t(w)*4u);
        return NORTHSTAR_UI_OK;
    });
}
int32_t get_rect(void* raw,NorthStarUIHandle id,NorthStarUIRect* out) noexcept {
    if(!raw||!id||!out)return NORTHSTAR_UI_INVALID_ARGUMENT;
    const auto& ctx=*static_cast<const Context*>(raw);
    auto it=ctx.nodes.find(id);
    if(it==ctx.nodes.end())return NORTHSTAR_UI_NOT_FOUND;
    auto number=[&](const Node& n,const char* key,double* v) {
        auto* p=prop(n,key);
        if(!p||p->kind!=NORTHSTAR_UI_VALUE_NUMBER)return false;
        *v=p->number;return true;
    };
    double x=0,y=0,w=0,h=0;
    if(!number(it->second,"width",&w)||!number(it->second,"height",&h))
        return NORTHSTAR_UI_UNSUPPORTED;
    // Flex-column children often omit x/y. The CEF DOM lays these out
    // relative to the parent's padding and earlier siblings. The engine
    // must provide the same bounds to decide whether gameplay input can
    // be intercepted before forwarding to Chromium.
    auto current=id;
    for(unsigned depth=0;current&&depth<64;++depth) {
        auto child=ctx.nodes.find(current);
        if(child==ctx.nodes.end())return NORTHSTAR_UI_NOT_FOUND;
        double px=0,py=0;
        bool const hasX=number(child->second,"x",&px);
        bool const hasY=number(child->second,"y",&py);
        x+=px;y+=py;
        auto const parent=child->second.parent;
        if(!parent){current=0;break;}
        auto ancestor=ctx.nodes.find(parent);
        if(ancestor==ctx.nodes.end())return NORTHSTAR_UI_NOT_FOUND;
        if(!hasX&&!hasY) {
            double padding=0,gap=0;
            number(ancestor->second,"padding",&padding);
            number(ancestor->second,"gap",&gap);
            padding=std::clamp(padding,0.,2048.);
            gap=std::clamp(gap,0.,512.);
            x+=padding;y+=padding;
            for(auto sibling=ctx.nodes.begin();sibling!=ctx.nodes.end();++sibling) {
                if(sibling->first==current)break;
                if(sibling->second.parent!=parent)continue;
                if(prop(sibling->second,"x")||prop(sibling->second,"y"))
                    continue; // absolute-positioned siblings leave normal flow
                double preceding=0;
                if(number(sibling->second,"height",&preceding))
                    y+=std::max(0.,preceding);
                y+=gap;
            }
        }
        current=parent;
    }
    if(current)return NORTHSTAR_UI_UNSUPPORTED;
    *out={float(x),float(y),float(w),float(h)};
    if(GetEnvironmentVariableW(L"NORTHSTARCPP_CEF_TRACE_LIFECYCLE",nullptr,0))
        std::fprintf(stderr,"CEF-INPUT rect id=%llu (%.1f %.1f %.1f %.1f)\n",
             static_cast<unsigned long long>(id),x,y,w,h);
    return NORTHSTAR_UI_OK;
}
int32_t pointer(void* raw,float x,float y,uint32_t phase) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!std::isfinite(x)||!std::isfinite(y)||phase>2)
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid mouse input");
        auto& ctx=*static_cast<Context*>(raw);
        if(GetEnvironmentVariableW(L"NORTHSTARCPP_CEF_TRACE_LIFECYCLE",nullptr,0))
            std::fprintf(stderr,"CEF-INPUT pointer ctx=%p x=%.1f y=%.1f phase=%u ready=%d browser=%d\n",
                         &ctx,x,y,phase,int(ctx.ready),int(ctx.browser!=nullptr));
        if(!ctx.browser)return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF browser unavailable");
        cef_mouse_event_t mouse{};mouse.x=int(x);mouse.y=int(y);
        // A release and a hover must not retain the down-button modifier.
        mouse.modifiers=phase==1?EVENTFLAG_LEFT_MOUSE_BUTTON:0;
        ctx.mouse_x=mouse.x;ctx.mouse_y=mouse.y;
        auto* host=ctx.browser->get_host(ctx.browser);
        if(!host)return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF host unavailable");
        if(phase==2)host->send_mouse_move_event(host,&mouse,0);
        else {
            if(phase==1)host->set_focus(host,1);
            host->send_mouse_click_event(host,&mouse,MBT_LEFT,phase==0,1);
        }
        drop(host);
        return NORTHSTAR_UI_OK;
    });
}
int32_t keyboard(void* raw,uint32_t key,uint32_t down,NorthStarUIString text) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!check(text)||down>1)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid key input");
        auto& ctx=*static_cast<Context*>(raw);
        if(!ctx.browser)return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF browser unavailable");
        auto* host=ctx.browser->get_host(ctx.browser);
        if(!host)return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF host unavailable");
        if(key) {
            cef_key_event_t event{};
            event.size=sizeof(event);
            event.type=down?KEYEVENT_RAWKEYDOWN:KEYEVENT_KEYUP;
            event.windows_key_code=int(key);
            event.native_key_code=int(MapVirtualKeyW(key,MAPVK_VK_TO_VSC)<<16);
            host->send_key_event(host,&event);
        }
        if(down&&text.length) {
            auto w=wide(copy(text));
            for(auto c:w) {
                cef_key_event_t character{};
                character.size=sizeof(character);
                character.type=KEYEVENT_CHAR;
                character.windows_key_code=int(c);
                character.character=c;
                character.unmodified_character=c;
                character.focus_on_editable_field=1;
                host->send_key_event(host,&character);
            }
        }
        drop(host);
        return NORTHSTAR_UI_OK;
    });
}
int32_t composition(void* raw,NorthStarUIString text,uint32_t commit) noexcept {
    return guarded([&]()->int32_t{
        if(!raw||!check(text)||commit>1)
            return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Invalid IME composition");
        auto& ctx=*static_cast<Context*>(raw);
        if(ctx.pumping)return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Reentrant IME");
        if(!ctx.browser)return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF browser unavailable");
        auto* host=ctx.browser->get_host(ctx.browser);
        if(!host)return fail(NORTHSTAR_UI_BACKEND_FAILURE,"CEF host unavailable");
        struct Release {cef_browser_host_t* host;~Release(){drop(host);}} release{host};
        auto characters=wide(copy(text)); // UTF-8 validated before crossing ABI.
        auto value=cef_str(characters);
        if(commit) {
            // CEF 150 OSR C API ImeCommitText did not produce an editable-field
            // change in our GNU build. Commit the OS-supplied UTF-16 text
            // exactly once via CHAR events, after canceling transient preedit.
            host->ime_cancel_composition(host);
            for(auto character:characters) {
                cef_key_event_t key{};
                key.size=sizeof(key);
                key.type=KEYEVENT_CHAR;
                key.windows_key_code=int(character);
                key.character=character;
                key.unmodified_character=character;
                key.focus_on_editable_field=1;
                host->send_key_event(host,&key);
            }
        }else if(characters.empty()) {
            host->ime_cancel_composition(host);
        }else {
            cef_composition_underline_t underline{};
            underline.size=sizeof(underline);
            underline.range={0,static_cast<uint32_t>(characters.size())};
            underline.color=0xffc8dfff;
            underline.background_color=0;
            underline.style=CEF_CUS_SOLID;
            cef_range_t selection{static_cast<uint32_t>(characters.size()),
                                  static_cast<uint32_t>(characters.size())};
            host->ime_set_composition(host,&value,1,&underline,nullptr,&selection);
        }
        return NORTHSTAR_UI_OK;
    });
}
int32_t wheel(void* raw,float dx,float dy) noexcept {
    if(!raw||!std::isfinite(dx)||!std::isfinite(dy))
        return NORTHSTAR_UI_INVALID_ARGUMENT;
    auto& ctx=*static_cast<Context*>(raw);
    if(!ctx.browser)return NORTHSTAR_UI_BACKEND_FAILURE;
    auto* host=ctx.browser->get_host(ctx.browser);
    if(!host)return NORTHSTAR_UI_BACKEND_FAILURE;
    cef_mouse_event_t mouse{};mouse.x=ctx.mouse_x;mouse.y=ctx.mouse_y;
    host->send_mouse_wheel_event(host,&mouse,int(dx),int(dy));
    drop(host);
    return NORTHSTAR_UI_OK;
}
int32_t focused(void* raw,NorthStarUIHandle* handle) noexcept {
    if(!raw||!handle)return NORTHSTAR_UI_INVALID_ARGUMENT;
    *handle=static_cast<Context*>(raw)->focused;
    return NORTHSTAR_UI_OK;
}
int32_t get_frame_serial(void* raw,uint64_t* out_serial) noexcept {
    if(!raw||!out_serial)return NORTHSTAR_UI_INVALID_ARGUMENT;
    const auto& ctx=*static_cast<Context const*>(raw);
    if(ctx.closed||!on_ui_thread())
        return fail(NORTHSTAR_UI_INVALID_ARGUMENT,"Frame query on closed/wrong thread");
    *out_serial=ctx.frame_serial;
    return NORTHSTAR_UI_OK;
}
const NorthStarUIApi ui_api{sizeof(NorthStarUIApi),NORTHSTAR_UI_FEATURE_OFFSCREEN,
    create_context,destroy_context,create_element,destroy_element,
    set_property,get_property_json,set_callback,dispatch_event,pump_events,resize,render};
const NorthStarUIRasterApi raster_api{sizeof(NorthStarUIRasterApi),0,draw_rgba,get_rect,pointer};
const NorthStarUIInputApi input_api{sizeof(NorthStarUIInputApi),0,keyboard,composition,wheel,focused};
const NorthStarUIHtmlApi html_api{sizeof(NorthStarUIHtmlApi),0,set_markup,set_stylesheet};
const NorthStarUIFrameApi frame_api{sizeof(NorthStarUIFrameApi),0,get_frame_serial};
const NorthStarModule ui_module{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
    NORTHSTARCPP_CAPABILITY_UI,"cef","0.3.0-gnu",
    NORTHSTARCPP_UI_ABI,sizeof(ui_api),&ui_api,last_error};
const NorthStarModule raster_module{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
    NORTHSTARCPP_CAPABILITY_UI,"cef","0.3.0-gnu",
    NORTHSTARCPP_UI_RASTER_ABI,sizeof(raster_api),&raster_api,last_error};
const NorthStarModule input_module{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
    NORTHSTARCPP_CAPABILITY_UI,"cef","0.3.0-gnu",
    NORTHSTARCPP_UI_INPUT_ABI,sizeof(input_api),&input_api,last_error};
const NorthStarModule html_module{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
    NORTHSTARCPP_CAPABILITY_UI,"cef","0.3.0-gnu",
    NORTHSTARCPP_UI_HTML_ABI,sizeof(html_api),&html_api,last_error};
const NorthStarModule frame_module{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
    NORTHSTARCPP_CAPABILITY_UI,"cef","0.3.0-gnu",
    NORTHSTARCPP_UI_FRAME_ABI,sizeof(frame_api),&frame_api,last_error};
} // namespace

extern "C" NORTHSTARCPP_MODULE_EXPORT const NorthStarModule*
northstar_module_query(uint32_t host,const char* capability,uint32_t version) {
    if(host!=NORTHSTARCPP_MODULE_ABI||!capability||
       std::strcmp(capability,NORTHSTARCPP_CAPABILITY_UI)!=0)return nullptr;
    switch(version) {
        case NORTHSTARCPP_UI_ABI:return &ui_module;
        case NORTHSTARCPP_UI_RASTER_ABI:return &raster_module;
        case NORTHSTARCPP_UI_INPUT_ABI:return &input_module;
        case NORTHSTARCPP_UI_HTML_ABI:return &html_module;
        case NORTHSTARCPP_UI_FRAME_ABI:return &frame_module;
        default:return nullptr;
    }
}
