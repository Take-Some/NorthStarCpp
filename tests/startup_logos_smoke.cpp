// Startup logo manifest and GPU-UI document planning (provider-neutral).
#include "../engine/northstarcpp/modules/editor/window_startup_logos.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace northstarcpp::startup_logos;
using northstarcpp::UiDocument;
using namespace std::chrono_literals;
static void require(bool b,char const* why) {
    if(!b)throw std::runtime_error(why);
}
int main() {
    try {
        auto d=defaults();
        require(d.cards.size()==3&&d.enabled&&d.skippable,"bad defaults");
        require(safe_shader("ui/startup/intro.hlsl",".hlsl"),"valid HLSL rejected");
        require(safe_shader("ui/startup/intro.spv",".spv"),"valid SPIR-V rejected");
        require(!safe_shader("ui/../private.frag",".frag"),"path traversal accepted");
        require(safe_image("ui/logos.ytd@northstar"),"valid logo reference rejected");
        require(!safe_image("../logos.ytd@test"),"path traversal accepted");
        auto parsed=parse_json(R"({
            "version":1,"enabled":true,"skippable":true,
            "shader_hlsl":"ui/startup/intro.hlsl",
            "shader_spirv":"ui/startup/intro.spv",
            "cards":[{"name":"NorthStar","subtitle":"Engine",
                      "credit":"Kayla's Systems","duration_ms":900,
                      "image":"ui/logos.ytd@northstar"}]})");
        require(parsed.cards.size()==1&&parsed.cards[0].image.size()>0,
                "manifest logo asset lost");
        Sequence sequence;
        sequence.configure(std::move(parsed));
        UiDocument screen;
        auto t=Clock::now();
        require(sequence.playing()&&sequence.sample(t,screen),"intro failed to start");
        require(screen.nodes.size()>=7,"startup UI missing elements");
        require(screen.nodes[0].kind==NORTHSTAR_UI_PANEL,"background absent");
        bool hlsl=false,spirv=false,image=false;
        for(auto const& node:screen.nodes) {
            image|=node.kind==NORTHSTAR_UI_IMAGE;
            for(auto const& prop:node.properties) {
                hlsl|=prop.first=="ui_shader_hlsl"&&
                      prop.second.text=="ui/startup/intro.hlsl";
                spirv|=prop.first=="ui_shader_spirv"&&
                      prop.second.text=="ui/startup/intro.spv";
            }
        }
        require(hlsl&&spirv&&image,"shader/image contracts missing");
        require(sequence.sample(t+400ms,screen),"intro advanced too early");
        require(!sequence.sample(t+910ms,screen),"intro failed to expire");
        sequence.finish();
        require(!sequence.playing(),"intro state not reset");

        sequence.configure(defaults());
        require(sequence.sample(t,screen),"default intro not initialized");
        sequence.skip();
        require(!sequence.sample(t+10ms,screen),"user skip ignored");
        sequence.finish();
        auto required=defaults();
        required.skippable=false;
        sequence.configure(required);
        require(sequence.sample(t,screen),"mandatory intro not initialized");
        sequence.skip();
        require(sequence.sample(t+10ms,screen),"unskippable card was skipped");
        sequence.finish();

        for(std::string bad:{
                R"({"version":2,"cards":[]})",
                R"({"version":1,"cards":[{"name":"","duration_ms":1100}]})",
                R"({"version":1,"cards":[{"name":"x","duration_ms":100}]})",
                R"({"version":1,"shader_spirv":"../bad.spv","cards":[]})"}) {
            bool rejected=false;
            try {(void)parse_json(bad);}catch(std::exception const&){rejected=true;}
            require(rejected,"malformed manifest accepted");
        }
        auto disabled=parse_json(R"({"version":1,"enabled":false,"cards":[]})");
        sequence.configure(disabled);
        require(!sequence.playing(),"disabled manifest still started");
        std::cout<<"NorthStar startup logos: PASS manifests, shaders, optional YTD images, timeline, skip, safety\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"NorthStar startup logos: FAIL "<<e.what()<<"\n";
        return 1;
    }
}
