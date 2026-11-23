// NorthStarCpp unified terminal diagnostics: UTC, severity, channel, text.
// No terminal escape codes are written to .log/.ulog sinks.
// Native early/legacy messages can be routed to engine.logger via ScopedSink.
#pragma once
#include <algorithm>
#include <cstdarg>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace northstarcpp::diagnostics::console {

enum class Level {trace,debug,info,warn,error,fatal};
using Sink=std::function<void(Level,std::string_view,std::string_view)>;

inline char const* name(Level level) noexcept {
    switch(level) {
    case Level::trace:return "TRACE";
    case Level::debug:return "DEBUG";
    case Level::info:return "INFO";
    case Level::warn:return "WARN";
    case Level::error:return "ERROR";
    case Level::fatal:return "FATAL";
    }
    return "INFO";
}

inline std::string clean(std::string_view source) {
    std::string result;
    result.reserve(std::min(source.size(),std::size_t(65536)));
    for(auto const byte:source) {
        if(result.size()>=65536)break;
        auto const ch=static_cast<unsigned char>(byte);
        if(ch==0)result+="\\0";
        else if(ch=='\r' || ch=='\n')result+=' '; // one record per line
        else if(ch=='\t' || ch>=0x20)result.push_back(char(ch));
        else result+='?'; // no embedded ANSI/control injection
    }
    while(!result.empty() && result.back()==' ')result.pop_back();
    return result;
}

inline std::string parse_channel(std::string& message,Level& level,
                                 std::string_view fallback="engine.native") {
    std::string channel(fallback);
    auto const tag=[&](std::string_view label,Level assigned) {
        if(message.rfind(label,0)==0) {
            level=assigned;message.erase(0,label.size());
            while(!message.empty() && message.front()==' ')message.erase(0,1);
            return true;
        }
        return false;
    };
    if(!tag("[PERF]",Level::info) &&
       !tag("[WARN]",Level::warn) &&
       !tag("[WARNING]",Level::warn) &&
       !tag("[ERROR]",Level::error) &&
       !tag("[FATAL]",Level::fatal) &&
       !tag("[DEBUG]",Level::debug) &&
       !tag("[TRACE]",Level::trace))
        tag("[INFO]",Level::info);
    if(message.size()>=3 && message.front()=='[') {
        auto const end=message.find(']');
        if(end!=std::string::npos && end>1 && end<=130) {
            bool const valid=std::all_of(message.begin()+1,message.begin()+end,
                [](unsigned char ch){return
                    (ch>='a'&&ch<='z') || (ch>='A'&&ch<='Z') ||
                    (ch>='0'&&ch<='9') || ch=='-' || ch=='_' || ch=='.';});
            if(valid) {
                channel=message.substr(1,end-1);
                message.erase(0,end+1);
                if(!message.empty() && message.front()==' ')message.erase(0,1);
            }
        }
    }
    // A few legacy emitters end in a literal backslash + n.
    if(message.size()>=2 && message.compare(message.size()-2,2,"\\n")==0)
        message.resize(message.size()-2);
    return channel;
}

struct Bridge {
    std::mutex mutex;
    std::condition_variable drained;
    Sink sink;
    bool mirror_to_console=true;
    std::size_t in_flight=0;
};
inline Bridge& bridge() {
    static Bridge value;
    return value;
}
class ScopedSink final {
public:
    ScopedSink(Sink sink,bool mirror_to_console) {
        auto& state=bridge();
        std::lock_guard<std::mutex> guard(state.mutex);
        state.sink=std::move(sink);
        state.mirror_to_console=mirror_to_console;
    }
    ~ScopedSink() {
        auto& state=bridge();
        std::unique_lock<std::mutex> guard(state.mutex);
        state.sink={};
        state.mirror_to_console=true;
        // A logging thread may have copied the callback before revoke.
        // Drain it before the owning Logger is destroyed.
        state.drained.wait(guard,[&]{return state.in_flight==0;});
    }
    ScopedSink(ScopedSink const&)=delete;
    ScopedSink& operator=(ScopedSink const&)=delete;
};

inline void raw(Level level,std::string_view channel,
                std::string_view message) noexcept {
    try {
        auto const safe_channel=clean(channel);
        auto const safe_message=clean(message);
#ifdef _WIN32
        SYSTEMTIME utc{};GetSystemTime(&utc);
        char stamp[48]{};
        std::snprintf(stamp,sizeof(stamp),
            "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
            utc.wYear,utc.wMonth,utc.wDay,
            utc.wHour,utc.wMinute,utc.wSecond,utc.wMilliseconds);
        auto const pid=GetCurrentProcessId();
        auto const tid=GetCurrentThreadId();
        std::string const prefix=std::string(stamp)+" ["+name(level)+
            "] ["+safe_channel+"] [pid:"+std::to_string(pid)+
            " tid:"+std::to_string(tid)+"] ";
        auto const line=prefix+safe_message+"\n";
        HANDLE const out=GetStdHandle(STD_ERROR_HANDLE);
        if(out==nullptr || out==INVALID_HANDLE_VALUE)return;
        static std::mutex output_mutex;
        std::lock_guard<std::mutex> guard(output_mutex);
        DWORD mode=0,written=0;
        if(!GetConsoleMode(out,&mode)) {
            // Redirected output defaults to plain UTF-8. A caller can opt in
            // to ANSI for capable pipes/terminals; NO_COLOR always wins.
            wchar_t forceColor[16]{},clicolorForce[16]{},clicolorValue[4]{};
            auto const fc=GetEnvironmentVariableW(
                L"FORCE_COLOR",forceColor,16);
            auto const cf=GetEnvironmentVariableW(
                L"CLICOLOR_FORCE",clicolorForce,16);
            bool const force=(fc>0 && fc<16 && !(fc==1 && forceColor[0]==L'0')) ||
                             (cf>0 && cf<16 && !(cf==1 && clicolorForce[0]==L'0'));
            bool const noColor=GetEnvironmentVariableW(L"NO_COLOR",nullptr,0)>0;
            bool const clicolorOff=GetEnvironmentVariableW(
                L"CLICOLOR",clicolorValue,4)==1 && clicolorValue[0]==L'0';
            if(force && !noColor && !clicolorOff) {
                char const* severityColor=level==Level::fatal?"\x1b[1;37;41m":
                    level==Level::error?"\x1b[1;31m":
                    level==Level::warn?"\x1b[1;33m":
                    level==Level::info?"\x1b[1;32m":
                    level==Level::debug?"\x1b[1;34m":"\x1b[1;37m";
                auto const colored=std::string("\x1b[36m")+stamp+
                    "\x1b[0m "+severityColor+"["+name(level)+"]\x1b[0m "+
                    "\x1b[35m["+safe_channel+"]\x1b[0m [pid:"+
                    std::to_string(pid)+" tid:"+std::to_string(tid)+"] "+
                    safe_message+"\n";
                (void)WriteFile(out,colored.data(),DWORD(colored.size()),
                                &written,nullptr);
            }else {
                (void)WriteFile(out,line.data(),DWORD(line.size()),
                                &written,nullptr);
            }
            return;
        }
        bool const no_color=GetEnvironmentVariableW(L"NO_COLOR",nullptr,0)>0;
        wchar_t clicolor[4]{};
        bool const clicolor_off=GetEnvironmentVariableW(
            L"CLICOLOR",clicolor,4)==1 && clicolor[0]==L'0';
        bool const color=!no_color && !clicolor_off;
        auto const to_wide=[](std::string_view text) {
            if(text.empty())return std::wstring{};
            int const n=MultiByteToWideChar(CP_UTF8,0,text.data(),
                                          int(text.size()),nullptr,0);
            if(n<=0)return std::wstring{};
            std::wstring w(std::size_t(n),L'\0');
            MultiByteToWideChar(CP_UTF8,0,text.data(),int(text.size()),
                                w.data(),n);
            return w;
        };
        auto const write_w=[&](std::string_view text) {
            auto const w=to_wide(text);
            if(!w.empty())(void)WriteConsoleW(out,w.data(),DWORD(w.size()),
                                              &written,nullptr);
        };
        if(!color) {write_w(line);return;}
        bool const vt=SetConsoleMode(out,mode|ENABLE_VIRTUAL_TERMINAL_PROCESSING)!=0;
        char const* const highlight =
            level==Level::fatal?"\x1b[1;37;41m":
            level==Level::error?"\x1b[1;38;2;255;100;100m":
            level==Level::warn?"\x1b[1;38;2;255;193;86m":
            level==Level::info?"\x1b[1;38;2;104;218;155m":
            level==Level::debug?"\x1b[1;38;2;111;171;255m":
                                  "\x1b[1;38;2;155;168;184m";
        auto const front=std::string(stamp)+" ";
        auto const severity=std::string("[")+name(level)+"]";
        auto const rest=" ["+safe_channel+"] [pid:"+std::to_string(pid)+
                        " tid:"+std::to_string(tid)+"] ";
        if(vt) {
            write_w("\x1b[38;2;96;200;230m"+front+"\x1b[0m");
            write_w(std::string(highlight)+severity+"\x1b[0m");
            write_w("\x1b[38;2;190;164;250m"+rest+"\x1b[0m");
            write_w(safe_message+"\n");
        }else{
            CONSOLE_SCREEN_BUFFER_INFO info{};
            if(!GetConsoleScreenBufferInfo(out,&info)){write_w(line);return;}
            WORD const initial=info.wAttributes;
            (void)SetConsoleTextAttribute(out,FOREGROUND_GREEN|
                                          FOREGROUND_BLUE|FOREGROUND_INTENSITY);
            write_w(front);
            WORD const c=level==Level::fatal || level==Level::error?
                FOREGROUND_RED|FOREGROUND_INTENSITY:
                level==Level::warn?
                FOREGROUND_RED|FOREGROUND_GREEN|FOREGROUND_INTENSITY:
                level==Level::info?
                FOREGROUND_GREEN|FOREGROUND_INTENSITY:
                FOREGROUND_BLUE|FOREGROUND_INTENSITY;
            (void)SetConsoleTextAttribute(out,c);write_w(severity);
            (void)SetConsoleTextAttribute(out,FOREGROUND_BLUE|
                                          FOREGROUND_RED|FOREGROUND_INTENSITY);
            write_w(rest);
            (void)SetConsoleTextAttribute(out,initial);write_w(safe_message+"\n");
        }
#else
        std::fprintf(stderr,"[%s] [%s] %s\n",
                     name(level),safe_channel.c_str(),safe_message.c_str());
#endif
    }catch(...) {}
}
inline void emit_record(Level level,std::string_view channel,
                 std::string_view message) noexcept {
    try {
        auto const safe_channel=clean(channel);
        auto const safe_message=clean(message);
        static thread_local bool reentrant=false;
        Sink sink;
        bool mirror=true;
        {
            auto& state=bridge();
            std::lock_guard<std::mutex> lock(state.mutex);
            if(!reentrant && state.sink) {
                sink=state.sink;
                mirror=state.mirror_to_console;
                ++state.in_flight;
            }
        }
        if(sink) {
            bool ok=false;
            try {
                reentrant=true;
                sink(level,safe_channel,safe_message);
                reentrant=false;
                ok=true;
            }catch(...) {reentrant=false;}
            {
                auto& state=bridge();
                std::lock_guard<std::mutex> lock(state.mutex);
                if(--state.in_flight==0)state.drained.notify_all();
            }
            if(ok) {
                if(mirror)raw(level,safe_channel,safe_message);
                return;
            }
        }
        raw(level,safe_channel,safe_message);
    }catch(...) {}
}
inline void emit_legacy(std::string message,Level level=Level::info,
                        std::string_view channel="engine.native") noexcept {
    auto const extracted=parse_channel(message,level,channel);
    emit_record(level,extracted,message);
}
inline void logf(char const* format,...) noexcept {
    if(!format)return;
    try {
        char buffer[16384]{};
        va_list args;
        va_start(args,format);
        auto const count=std::vsnprintf(buffer,sizeof(buffer),format,args);
        va_end(args);
        if(count<0) {emit_record(Level::error,"engine.diagnostics",
                          "Failed to format legacy log message");return;}
        std::size_t const size=std::min<std::size_t>(
            std::size_t(count),sizeof(buffer)-1);
        emit_legacy(std::string(buffer,size));
    }catch(...) {}
}

} // namespace northstarcpp::diagnostics::console
