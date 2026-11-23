// CEF child process, C API only. Built with GNU GCC/MinGW-w64.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "include/capi/cef_app_capi.h"

typedef int (*cef_execute_fn)(const cef_main_args_t*,cef_app_t*,void*);
int WINAPI WinMain(HINSTANCE instance,HINSTANCE prev,LPSTR command,int show) {
    (void)prev;(void)command;(void)show;
    HMODULE lib=LoadLibraryW(L"libcef.dll");
    if(!lib)return 101;
    cef_execute_fn execute=(cef_execute_fn)GetProcAddress(lib,"cef_execute_process");
    if(!execute){FreeLibrary(lib);return 102;}
    cef_main_args_t args={0};args.instance=instance;
    int result=execute(&args,NULL,NULL);
    FreeLibrary(lib);
    return result>=0?result:103;
}
