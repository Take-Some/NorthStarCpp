// Native startup audio timeline acceptance: real VFS NAC -> provider voices.
#include "../engine/northstarcpp/modules/editor/window_startup_logos.hpp"
#include "../engine/northstarcpp/modules/editor/window_startup_audio.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/nac.hpp>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace northstarcpp;
namespace fs=std::filesystem;
using namespace std::chrono_literals;
static void require(bool condition,char const* reason) {
    if(!condition)throw std::runtime_error(reason);
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        fs::path const shared=fs::absolute(argv[1]);
        auto const options=startup_logos::load({},shared);
        require(options.cards.size()==1,"Official intro must contain one logo only");
        require(options.cards[0].name=="NORTHSTAR" && options.cards[0].hide_text &&
                options.cards[0].subtitle.empty() && options.cards[0].credit.empty() &&
                options.cards[0].transition=="cut","Unexpected technology credits");
        require(options.audio_cues.size()==1,"Expected single original logo soundtrack");
        require(options.background_image=="boot/boot.ytd@bootbg",
                "Shared boot background is missing");
        require(options.cards[0].image=="boot/boot.ytd@bootimg",
                "Transparent boot logo is missing");
        require(options.cards.back().start_ms+
                options.cards.back().duration_ms==12300,
                "Timeline must retain the full original MP3");
        require(options.audio_cues.front().asset=="boot/logo.nac",
                "Original logo.mp3 is not the startup audio source");
        std::vector<nac::TrackInfo> tracks;
        std::string error;
        require(nac::inspect_file(shared/"boot/logo.nac",tracks,error),
                "Cannot inspect the logo.mp3 derived native NAC");
        require(tracks.size()==1&&tracks[0].id==3942835354u,
                "Expected one original logo.mp3 soundtrack");
        const auto duration_ms=tracks[0].frames*1000/tracks[0].sample_rate;
        require(duration_ms>=11900&&duration_ms<=12200,
                "Converted logo.mp3 playback duration was changed");
        AssetManager assets;
        assets.mount_directory("",shared);
        require(assets.size("boot/boot.ytd")>1000,"YTD not accessible via VFS");
        require(assets.size("boot/logo.nac")>1000,
                "Original logo NAC not accessible via VFS");
        require(assets.size("ui/startup/intro.spv")>20,
                "SPIR-V not accessible via VFS");
        startup_logos::Sequence timeline;
        timeline.configure(options);
        startup_logos::AudioPlayback audio({},shared);
        audio.load_reactivity(options.audio_envelope);
        require(assets.size(options.audio_envelope)>1000,
                "Precomputed MP3 envelope not mounted in VFS");
        auto const first=startup_logos::Clock::now();
        UiDocument frame;
        require(timeline.sample(first,frame),"Timeline failed to start");
        auto cues=timeline.due_audio();
        require(cues.size()==1 && cues.front().at_ms==0 &&
                cues.front().track_id==3942835354u,
                "Original logo cue not scheduled at zero");
        audio.tick(timeline.elapsed_ms(),cues);
        require(audio.active_voice_count()==1,
                "Audio provider did not play original logo NAC voice");
        auto const reactive=audio.reactivity(2200,0,12300,true);
        require(reactive.audio_locked,
                "GPU reactivity was not bound to the original NAC voice");
        require(std::abs(reactive.onset_progress[0]*12300.f-560.f)<.01f &&
                std::abs(reactive.onset_progress[1]*12300.f-1060.f)<.01f &&
                std::abs(reactive.onset_progress[2]*12300.f-1940.f)<.01f,
                "Absolute musical accents changed with clip duration");
        require(reactive.loudness>.8f,
                "Loud impact in logo.mp3 did not drive GPU RMS amplitude");
        require(reactive.spectral.has_value(),"FFT bands missing from audio frame");
        require((*reactive.spectral)[0]!=(*reactive.spectral)[2],
                "Spectral bands are not independent");
        auto const quiet=audio.reactivity(250,0,12300,true);
        require(quiet.loudness<reactive.loudness*.2f,
                "Audio crescendo not reflected in GPU intensity");
        auto const analysis_bytes=assets.read(options.audio_envelope);
        auto const analysis_json=std::string(
            analysis_bytes.begin(),analysis_bytes.end());
        require(startup_logos::AudioEnvelope::parse(analysis_json)
                .onset_ms[2]==1940,
            "Third measured audio crescendo onset changed");
        require(timeline.sample(first+120ms,frame),
                "Timeline expired too soon");
        require(timeline.due_audio().empty(),"Original logo cue emitted twice");
        audio.tick(timeline.elapsed_ms(),{});
        require(timeline.sample(first+4400ms,frame),
                "NorthStar logo missing during hold");
        require(timeline.due_audio().empty(),
                "Legacy generated audio cues still exist");
        audio.tick(timeline.elapsed_ms(),{});
        require(timeline.sample(first+8350ms,frame),
                "NorthStar logo missing during outro");
        require(timeline.due_audio().empty(),"Audio restarted unexpectedly");
        audio.tick(timeline.elapsed_ms(),{});
        const auto score=startup_logos::AudioEnvelope::parse(analysis_json);
        // Later cues are selected from real spectral rises, not arbitrary beats.
        for(auto ms:{4100u,5720u,7080u}) {
            auto before=score.bands_at(ms-100),after=score.bands_at(ms+100);
            require(before&&after&&((*after)[1]>(*before)[1]+.025f||
                                    (*after)[2]>(*before)[2]+.025f),
                    "Later cinematic cue no longer aligns with a spectral rise");
        }
        require(score.level_at(8500)<score.level_at(7500)*.55f &&
                score.level_at(10500)<.08f,"Audio coda timing changed");
        require(startup_logos::gpu_logo_motion(options),"Official logo requires stable GPU transform");
        UiDocument atlas_a,atlas_b;
        require(timeline.sample_at(3000,atlas_a)&&timeline.sample_at(8000,atlas_b),
                "Stable atlas timeline unavailable");
        require(atlas_a==atlas_b,"Logo atlas re-rasterizes during GPU animation");
        auto prior=startup_logos::gpu_logo_pose(options,0);
        require(prior.has_value(),"Missing GPU pose");
        for(unsigned ms=1;ms<12300;++ms) {
            auto pose=startup_logos::gpu_logo_pose(options,ms);
            require(pose.has_value()&&(*pose)[0]<=(*prior)[0]+0.000001f,
                    "Logo scale reverses direction or jitters");
            require(std::abs((*pose)[0]-(*prior)[0])<.0002f,
                    "Logo scale has discontinuous steps");
            prior=pose;
        }
        for(auto ms:{0u,560u,1060u,1940u,4300u,8400u,10850u,12299u}) {
            require(timeline.sample_at(ms,frame),"Single shot ended early");
            require(timeline.active_logos()==std::vector<std::size_t>{0},
                    "Unexpected active logo");
            unsigned images=0;
            for(auto const& node:frame.nodes) {
                if(node.kind==NORTHSTAR_UI_IMAGE)++images;
                require(node.kind!=NORTHSTAR_UI_TEXT,"Unexpected text in official intro");
            }
            require(images==1,"Single shot lost or duplicated logo");
        }
        timeline.skip();
        require(!timeline.sample(first+8400ms,frame),
                "Skip did not stop timeline");
        audio.stop();
        require(audio.active_voice_count()==0,"Skip did not cancel soundtrack");
        audio.seek(1940,options.audio_cues,120);
        require(audio.active_voice_count()==1,"Seek did not restore active NAC voice");
        require(audio.reactivity(2200,0,12300,true).audio_locked,
                "Seek lost audio-reactive timeline");
        audio.seek(12300,options.audio_cues);
        require(audio.active_voice_count()==0,"Seek after clip end resurrected voice");

        std::cout<<"NorthStar startup NAC timeline PASS: original audio, VFS, time-cues, provider voices, fades, skip\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"NorthStar startup NAC timeline FAIL: "<<error.what()<<"\n";
        return 1;
    }
}
