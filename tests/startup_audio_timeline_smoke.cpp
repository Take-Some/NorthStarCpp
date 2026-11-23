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
        require(options.cards.size()==3,"Logo clip count !=3");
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
        auto const reactive=audio.reactivity(2200,0,4300);
        require(reactive.audio_locked,
                "GPU reactivity was not bound to the original NAC voice");
        require(reactive.onset_progress[0]>.11f &&
                reactive.onset_progress[0]<.18f &&
                reactive.onset_progress[1]>.23f &&
                reactive.onset_progress[1]<.30f &&
                reactive.onset_progress[2]>.43f &&
                reactive.onset_progress[2]<.52f,
                "Detected audio rise times not transferred to GPU timeline");
        require(reactive.loudness>.8f,
                "Loud impact in logo.mp3 did not drive GPU RMS amplitude");
        auto const quiet=audio.reactivity(250,0,4300);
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
                "Technology clip missing from timeline");
        require(timeline.due_audio().empty(),
                "Legacy generated audio cues still exist");
        audio.tick(timeline.elapsed_ms(),{});
        require(timeline.sample(first+8350ms,frame),
                "Credits clip missing from timeline");
        require(timeline.due_audio().empty(),"Audio restarted unexpectedly");
        audio.tick(timeline.elapsed_ms(),{});
        timeline.skip();
        require(!timeline.sample(first+8400ms,frame),
                "Skip did not stop timeline");
        audio.stop();
        require(audio.active_voice_count()==0,"Skip did not cancel soundtrack");
        std::cout<<"NorthStar startup NAC timeline PASS: original audio, VFS, time-cues, provider voices, fades, skip\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"NorthStar startup NAC timeline FAIL: "<<error.what()<<"\n";
        return 1;
    }
}
