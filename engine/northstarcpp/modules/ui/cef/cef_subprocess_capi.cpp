// CEF renderer IPC bridge, compiled with GNU GCC/MinGW-w64 via the C API.
#include <windows.h>
#include "include/capi/cef_app_capi.h"
#include "include/cef_api_hash.h"
#include "include/capi/cef_render_process_handler_capi.h"
#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_v8_capi.h"
#include "include/capi/cef_process_message_capi.h"
#include "include/capi/cef_values_capi.h"
#include <atomic>
#include <cstring>
#include <cstdio>
#include <string>

namespace {
void debug_trace(const char* message) {
    if(!GetEnvironmentVariableA("NORTHSTARCPP_CEF_TRACE_V8",nullptr,0))return;
    char base[MAX_PATH]{},path[MAX_PATH]{};
    if(!GetTempPathA(MAX_PATH,base))return;
    std::snprintf(path,sizeof(path),"%snorthstar-cef-v8-%lu.txt",
                  base,static_cast<unsigned long>(GetCurrentProcessId()));
    if(FILE* f=std::fopen(path,"ab")) {
        std::fprintf(f,"%s\n",message);
        std::fclose(f);
    }
}
HMODULE dll=nullptr;
using ExecuteProcess=decltype(&cef_execute_process);
using CreateFunction=decltype(&cef_v8_value_create_function);
using CurrentContext=decltype(&cef_v8_context_get_current_context);
using CreateMessage=decltype(&cef_process_message_create);
using FreeString=decltype(&cef_string_userfree_utf16_free);
CreateFunction create_function=nullptr;
CurrentContext current_context=nullptr;
CreateMessage create_message=nullptr;
FreeString free_string=nullptr;

std::wstring view(cef_string_userfree_t s) {
    if(!s)return {};
    std::wstring text(reinterpret_cast<const wchar_t*>(s->str),s->length);
    free_string(s);
    return text;
}
cef_string_t borrow(const std::wstring& s) {
    cef_string_t result{};
    result.str=reinterpret_cast<decltype(result.str)>(const_cast<wchar_t*>(s.data()));
    result.length=s.size();
    return result;
}
template<class T> struct Handler {
    T api{};
    std::atomic<int> refs{1};
};
template<class T> Handler<T>* from(cef_base_ref_counted_t* base) {
    return reinterpret_cast<Handler<T>*>(base);
}
template<class T> void CEF_CALLBACK add(cef_base_ref_counted_t* b) {
    from<T>(b)->refs.fetch_add(1);
}
template<class T> int CEF_CALLBACK release(cef_base_ref_counted_t* b) {
    return from<T>(b)->refs.fetch_sub(1)==1;
}
template<class T> int CEF_CALLBACK one(cef_base_ref_counted_t* b) {
    return from<T>(b)->refs.load()==1;
}
template<class T> int CEF_CALLBACK at_least_one(cef_base_ref_counted_t* b) {
    return from<T>(b)->refs.load()>=1;
}
template<class T> void initialize(Handler<T>& h) {
    h.api.base.size=sizeof(T);
    h.api.base.add_ref=add<T>;h.api.base.release=release<T>;
    h.api.base.has_one_ref=one<T>;
    h.api.base.has_at_least_one_ref=at_least_one<T>;
}
Handler<cef_app_t> app;
Handler<cef_render_process_handler_t> renderer;
Handler<cef_v8_handler_t> js;

int CEF_CALLBACK js_execute(cef_v8_handler_t*,const cef_string_t*,
       cef_v8_value_t*,size_t count,cef_v8_value_t* const* args,
       cef_v8_value_t**,cef_string_t*) {
    debug_trace("js_execute entered");
    if(count!=4||!args[0]->is_int(args[0])||
       !args[1]->is_string(args[1])||!args[2]->is_string(args[2])||
       !args[3]->is_string(args[3])||!current_context||!create_message)
        return 0;
    auto ctx=current_context();
    if(!ctx)return 0;
    auto frame=ctx->get_frame(ctx);
    if(!frame){ctx->base.release(&ctx->base);return 0;}
    const std::wstring name=L"northstar.ui.event";
    auto msg_name=borrow(name);
    auto msg=create_message(&msg_name);
    if(!msg){frame->base.release(&frame->base);ctx->base.release(&ctx->base);return 0;}
    auto list=msg->get_argument_list(msg);
    if(!list||!list->set_size(list,4)){
        if(list)list->base.release(&list->base);
        msg->base.release(&msg->base);frame->base.release(&frame->base);
        ctx->base.release(&ctx->base);return 0;
    }
    list->set_int(list,0,args[0]->get_int_value(args[0]));
    for(size_t i=1;i<4;++i){
        auto s=args[i]->get_string_value(args[i]);
        const auto copy=view(s);
        auto borrowed=borrow(copy);
        list->set_string(list,i,&borrowed);
    }
    // send_process_message transfers ownership and invalidates message content.
    list->base.release(&list->base);
    frame->send_process_message(frame,PID_BROWSER,msg);
    frame->base.release(&frame->base);
    ctx->base.release(&ctx->base);
    return 1;
}

void CEF_CALLBACK context_created(cef_render_process_handler_t*,
        cef_browser_t*,cef_frame_t* frame,cef_v8_context_t* ctx) {
    debug_trace("context_created entered");
    if(!frame||!frame->is_main(frame)||!ctx||!create_function)return;
    const std::wstring function_name=L"northstarSend";
    auto key=borrow(function_name);
    auto fn=create_function(&key,&js.api);
    auto global=ctx->get_global(ctx);
    if(fn&&global) {
        const int installed=global->set_value_bykey(
            global,&key,fn,V8_PROPERTY_ATTRIBUTE_READONLY);
        debug_trace(installed?"northstarSend installed":"northstarSend installation failed");
    }
    if(global)global->base.release(&global->base);
    // set_value_bykey consumes the C API function reference; do not double-release fn.
}
cef_render_process_handler_t* CEF_CALLBACK get_renderer(cef_app_t*) {
    renderer.api.base.add_ref(&renderer.api.base);
    return &renderer.api;
}
}
int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR,int) {
    debug_trace("subprocess WinMain entered");
    dll=LoadLibraryW(L"libcef.dll");
    if(!dll)return 101;
    const auto hash=reinterpret_cast<decltype(&cef_api_hash)>(GetProcAddress(dll,"cef_api_hash"));
    if(!hash||!hash(CEF_API_VERSION,0))return 104;
    const auto execute=reinterpret_cast<ExecuteProcess>(
        GetProcAddress(dll,"cef_execute_process"));
    create_function=reinterpret_cast<CreateFunction>(
        GetProcAddress(dll,"cef_v8_value_create_function"));
    current_context=reinterpret_cast<CurrentContext>(
        GetProcAddress(dll,"cef_v8_context_get_current_context"));
    create_message=reinterpret_cast<CreateMessage>(
        GetProcAddress(dll,"cef_process_message_create"));
    free_string=reinterpret_cast<FreeString>(
        GetProcAddress(dll,"cef_string_userfree_utf16_free"));
    if(!execute||!create_function||!current_context||!create_message||!free_string)
        return 102;
    initialize(app);initialize(renderer);initialize(js);
    app.api.get_render_process_handler=get_renderer;
    renderer.api.on_context_created=context_created;
    js.api.execute=js_execute;
    cef_main_args_t main{};main.instance=instance;
    const int result=execute(&main,&app.api,nullptr);
    FreeLibrary(dll);
    return result>=0?result:103;
}
