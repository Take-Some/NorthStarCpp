// Startup logo manifest and GPU-UI document planning (provider-neutral).
#include "../engine/northstarcpp/modules/editor/window_startup_logos.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <filesystem>
#include <sstream>

using namespace northstarcpp::startup_logos;
using northstarcpp::UiDocument;
using namespace std::chrono_literals;
static void require(bool b,char const* why) {
    if(!b)throw std::runtime_error(why);
}
int main(int argc,char** argv) {
    try {
        auto d=defaults();
        require(d.cards.size()==1&&d.enabled&&d.skippable,"bad fallback defaults");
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
        // The public schema is a JSON array, not a native preconfigured list.
        // With just one, or twelve, logos the same C++ Sequence works.
        auto dynamic_one=parse_json(R"({
          "version":1,"logos":[
          {"name":"NorthStar","path":"boot/boot.ytd@bootimg",
           "effect":"audio_ripple","start_ms":0,"duration_ms":4300}]})");
        require(dynamic_one.cards.size()==1 &&
                dynamic_one.cards[0].image=="boot/boot.ytd@bootimg" &&
                dynamic_one.cards[0].effect=="audio_ripple",
                "One-item logos JSON path/effect not accepted");
        {
            std::ostringstream json;
            json<<"{\"version\":1,\"logos\":[";
            for(int index=0;index<12;++index) {
                if(index)json<<",";
                json<<"{\"name\":\"Logo"
                    <<index<<"\",\"path\":\"boot/test.ytd@item"
                    <<index<<"\",\"duration_ms\":5000}";
            }
            json<<"]}";
            auto dynamic_many=parse_json(json.str());
            require(dynamic_many.cards.size()==12,
                "Logo array size incorrectly capped at a compiled-in count");
            require(dynamic_many.cards[11].start_ms==55000 &&
                    dynamic_many.cards[11].image=="boot/test.ytd@item11",
                    "Logo positions or VFS paths not read from JSON array");
            Sequence long_sequence;
            long_sequence.configure(dynamic_many);
            UiDocument long_frame;
            const auto virtual_start=Clock::now();
            require(long_sequence.sample(virtual_start,long_frame),
                    "Long timeline failed to initialize");
            require(long_sequence.sample(virtual_start+56s,long_frame),
                    "Dynamic logos timeline unexpectedly capped at 30 seconds");
            require(!long_sequence.sample(virtual_start+60s,long_frame),
                    "Dynamic logos timeline failed to finish");
        }
        if(argc>1) {
            const auto shared=std::filesystem::path(argv[1]);
            boost::property_tree::ptree source;
            boost::property_tree::read_json(
                (shared/"ui/startup/logos.json").string(),source);
            auto const& authored=source.get_child("logos");
            const auto actual=load({},shared);
            require(actual.cards.size()==authored.size(),
                    "Actual sharedAssets logo count differs from JSON array");
            const auto audio_authored=source.get_child_optional("audio_cues");
            require(actual.audio_cues.size()==
                    (audio_authored?audio_authored->size():0u),
                    "Actual sharedAssets audio cue count differs from JSON");
        }
        // Advanced producer timeline: independent image clips, explicit gaps,
        // visual keyframe curves and a real 400-ms overlapping crossfade.
        auto advanced=parse_json(R"({
          "version":1,
          "logos":[
            {"name":"A","path":"boot/demo.ytd@a","duration_ms":1500,
             "fade_ms":100,"keyframes":[
               {"time_ms":0,"opacity":0,"scale":1,"easing":"linear"},
               {"time_ms":1000,"opacity":1,"scale":1.5,"easing":"linear"}]},
            {"name":"B","path":"boot/demo.ytd@b","duration_ms":1000,
             "transition":"crossfade","transition_ms":400,
             "audio_cues":[{"asset":"boot/logo.nac","track_id":21,
                            "at_ms":150,"duration_ms":250}],
             "keyframes":[
                {"time_ms":0,"opacity":0.5,"offset_y":30},
                {"time_ms":400,"opacity":1,"offset_y":0,"easing":"ease_out_cubic"}]},
            {"name":"C","duration_ms":1200,"fade_ms":100},
            {"name":"D","start_ms":3700,"duration_ms":1000}
          ],
          "audio_cues":[{"asset":"boot/logo.nac","track_id":12,
                         "at_ms":1100,"duration_ms":250}]
        })");
        require(advanced.cards.size()==4 &&
                advanced.cards[1].start_ms==1100 &&
                advanced.cards[2].start_ms==2100 &&
                advanced.cards[3].start_ms==3700,
                "Crossfade/automatic scheduling of multi-logos is incorrect");
        auto halfway=evaluate_keyframes(advanced.cards.front(),500);
        require(std::abs(halfway.opacity-.5f)<.0001f &&
                std::abs(halfway.scale-1.25f)<.0001f,
                "Declarative linear animation is not interpolated correctly");
        auto entering=evaluate_keyframes(advanced.cards[1],200);
        require(entering.offset_y>0 && entering.offset_y<30,
                "Eased position track does not interpolate");
        Sequence compositor;
        compositor.configure(advanced);
        UiDocument mixed;
        auto epoch=Clock::now();
        require(compositor.sample(epoch,mixed),"Failed initial advanced frame");
        require(compositor.active_logos().size()==1,
                "Expected one logo before crossfade");
        require(compositor.sample(epoch+1250ms,mixed),
                "Crossfade time rejected");
        require(compositor.active_logos().size()==2,
                "Crossfade does not composite TWO logos in one frame");
        std::size_t images=0;
        std::vector<std::string> node_ids;
        for(auto const& node:mixed.nodes) {
            if(node.kind==NORTHSTAR_UI_IMAGE&&
               node.id.find("__intro.image")==0)++images;
            require(std::find(node_ids.begin(),node_ids.end(),node.id)==node_ids.end(),
                    "Timeline crossfade creates colliding UI entity IDs");
            node_ids.push_back(node.id);
        }
        require(images==2,"Both image logos were not composited");
        auto due=compositor.due_audio();
        require(due.size()==2&&due[0].at_ms==1100 &&
                due[1].at_ms==1250 && due[1].track_id==21,
                "Local and global audio tracks were not merged by time");
        require(compositor.due_audio().empty(),"Crossfade double-triggered audio cue");
        require(compositor.sample(epoch+1600ms,mixed),
                "Following clip failed");
        require(compositor.active_logos().size()==1,
                "Outgoing clip was not removed after transition");
        require(compositor.sample(epoch+3500ms,mixed),
                "Gap was treated as finished sequence");
        require(compositor.active_logos().empty(),"Explicit timeline gap lost");
        require(compositor.sample(epoch+4200ms,mixed),
                "Fourth logo after gap not reachable");
        require(compositor.active_logos().size()==1,
                "Fourth logo not visible");
        require(!compositor.sample(epoch+4700ms,mixed),
                "Advanced sequence did not finish at its last clip");
        require(compositor.total_duration_ms()==4700,
                "Wrong multi-logo timeline duration");

        // Local-only soundtracks must sort by absolute time even when an
        // earlier logo contains a later cue and there are no global cues.
        auto local_audio_only=parse_json(R"({
          "version":1,"logos":[
            {"name":"A","duration_ms":1000,
             "audio_cues":[{"asset":"boot/logo.nac","track_id":9,
                            "at_ms":900,"duration_ms":100,"fade_out_ms":50}]},
            {"name":"B","duration_ms":1000,
             "transition":"crossfade","transition_ms":300,
             "audio_cues":[{"asset":"boot/logo.nac","track_id":7,
                            "at_ms":0,"duration_ms":100,"fade_out_ms":50}]}
          ]})");
        require(local_audio_only.audio_cues.size()==2 &&
                local_audio_only.audio_cues[0].at_ms==700 &&
                local_audio_only.audio_cues[1].at_ms==900,
                "Clip-local overlapping sounds were not merged chronologically");
        Sequence local_audio_sequence;
        local_audio_sequence.configure(local_audio_only);
        UiDocument local_frame;
        auto local_epoch=Clock::now();
        require(local_audio_sequence.sample(local_epoch,local_frame),
                "Audio-only visual sequence failed to start");
        require(local_audio_sequence.sample(local_epoch+750ms,local_frame),
                "Crossfade audio time 750 not reachable");
        auto local_due=local_audio_sequence.due_audio();
        require(local_due.size()==1&&local_due.front().track_id==7,
                "Overlapping logo audio track was dispatched too late");
        require(local_audio_sequence.sample(local_epoch+950ms,local_frame),
                "Crossfade audio time 950 not reachable");
        local_due=local_audio_sequence.due_audio();
        require(local_due.size()==1&&local_due.front().track_id==9,
                "Earlier logo's delayed audio event was lost");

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
                R"({"version":1,"shader_spirv":"../bad.spv","cards":[]})",
                R"({"version":1,"logos":[{"name":"T","path":"../unsafe.ytd@x"}]})",
                R"({"version":1,"logos":[{"name":"T","path":"boot/a.ytd@x","effect":"unknown"}]})",
                R"({"version":1,"logo_count":3,"logos":[{"name":"T"}]})",
                R"({"version":1,"cards":[],"logos":[]})",
                R"({"version":1,"logos":[{"name":"A","transition":"crossfade","transition_ms":300}]})",
                R"({"version":1,"logos":[{"name":"A","keyframes":[{"time_ms":40,"opacity":1},{"time_ms":40,"opacity":.4}]}]})",
                R"({"version":1,"logos":[{"name":"A","keyframes":[{"time_ms":10,"scale":99}]}]})",
                R"({"version":1,"logos":[{"name":"A","transition":"wiper"}]})"}) {
            bool rejected=false;
            try {(void)parse_json(bad);}catch(std::exception const&){rejected=true;}
            require(rejected,"malformed manifest accepted");
        }
        auto disabled=parse_json(R"({"version":1,"enabled":false,"cards":[]})");
        sequence.configure(disabled);
        require(!sequence.playing(),"disabled manifest still started");
        std::cout<<"NorthStar startup logos: PASS JSON logos[] path/count (1/12/real), legacy cards, shaders, timeline, safety\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"NorthStar startup logos: FAIL "<<e.what()<<"\n";
        return 1;
    }
}
