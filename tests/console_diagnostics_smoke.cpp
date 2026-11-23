#include "../engine/northstarcpp/modules/shared/console_diagnostics.hpp"
#include <cassert>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc,char** argv) {
    using namespace northstarcpp::diagnostics::console;
    if(argc==2 && std::string_view(argv[1])=="--probe") {
        raw(Level::info,"engine.assets","mounted shared.nsp");
        raw(Level::warn,"qt","QFont::setPointSize invalid (-1)");
        return 0;
    }
    try {
        struct Event {Level level;std::string channel;std::string message;};
        std::vector<Event> events;
        {
            ScopedSink capture([&](Level level,std::string_view channel,
                                   std::string_view message) {
                events.push_back({level,std::string(channel),std::string(message)});
            },false);
            emit_legacy("[PERF] [engine.material] slot test.ymat 490 ms\n");
            logf("[WARN] [engine.editor.vfs] cannot mount: %s\n","archive missing");
            logf("[INFO] [engine.assets] mounted NSP %s priority=%d",
                 "shared.nsp",-100);
            emit_record(Level::error,"qt","QFont::setPointSize: Point size <= 0 (-1)");
            logf("[INFO] [engine.sky] sky preset loaded\\n");
        }
        if(events.size()!=5)throw std::runtime_error("expected 5 canonical events");
        if(events[0].level!=Level::info ||
           events[0].channel!="engine.material" ||
           events[0].message!="slot test.ymat 490 ms")
            throw std::runtime_error("PERF format invalid");
        if(events[1].level!=Level::warn ||
           events[1].channel!="engine.editor.vfs" ||
           events[1].message!="cannot mount: archive missing")
            throw std::runtime_error("VFS warning format invalid");
        if(events[2].channel!="engine.assets" ||
           events[2].message!="mounted NSP shared.nsp priority=-100")
            throw std::runtime_error("Asset mount format invalid");
        if(events[3].channel!="qt" || events[3].level!=Level::error)
            throw std::runtime_error("Qt severity invalid");
        if(events[4].message!="sky preset loaded")
            throw std::runtime_error("legacy literal newline not stripped");
        auto text=clean("line one\nline two\x1b[31m");
        if(text.find('\n')!=std::string::npos ||
           text.find('\x1b')!=std::string::npos ||
           text.find("line one line two")!=0)
            throw std::runtime_error("escape/control sequence not sanitized");
        if(std::string(name(Level::fatal))!="FATAL")
            throw std::runtime_error("severity table incomplete");

        std::atomic<bool> entered{false},proceed{false},destroyed{false};
        auto scope=std::make_unique<ScopedSink>(
            [&](Level,std::string_view,std::string_view) {
                entered=true;
                while(!proceed.load())std::this_thread::sleep_for(
                    std::chrono::milliseconds(1));
            },false);
        std::thread logThread([&]{
            emit_record(Level::info,"engine.smoke","in-flight logger event");
        });
        while(!entered.load())std::this_thread::yield();
        std::thread closeThread([&]{scope.reset();destroyed=true;});
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        if(destroyed.load())throw std::runtime_error(
            "logger sink destroyed before active writer finished");
        proceed=true;
        logThread.join();
        closeThread.join();
        if(!destroyed.load())
            throw std::runtime_error("logger callback drain failed");
        std::cout<<"console_diagnostics_smoke: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"console_diagnostics_smoke: FAIL "<<e.what()<<"\n";
        return 1;
    }
}
