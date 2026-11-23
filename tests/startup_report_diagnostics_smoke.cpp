#include "startup_report.hpp"
#include <stdexcept>
#include <string>
#include <vector>
#include <iostream>

int main() {
    using northstarcpp::diagnostics::StartupReport;
    try {
        StartupReport report;
        std::vector<std::string> messages;
        report.set_sink([&](StartupReport::Severity,std::string const& msg) {
            messages.push_back(msg);
        });
        report.info("editor.api.service","provider=\"plugin\nnewline\"");
        report.measure("qt.window.setup_ui",[]{});
        report.complete("READY");
        if(messages.size()!=4)
            throw std::runtime_error("Unexpected startup event count");
        if(messages[0].find("detail=\"provider=\\\"plugin newline\\\"\"")==
           std::string::npos)
            throw std::runtime_error("Unescaped diagnostic metadata");
        for(auto const& item:messages)
            if(item.find('\n')!=std::string::npos ||
               item.find('\r')!=std::string::npos)
                throw std::runtime_error("Multiline startup log injection");
        if(!report.completed() || report.failure_count())
            throw std::runtime_error("Ready startup report failed");
        std::cout<<"startup_report_diagnostics_smoke: PASS\n";
        return 0;
    }catch(std::exception const& ex) {
        std::cerr<<"startup_report_diagnostics_smoke: FAIL "<<ex.what()<<"\n";
        return 1;
    }
}
