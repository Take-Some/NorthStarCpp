#pragma once
// Event-driven soundtrack for the NorthStar pre-game timeline.
// Each sample is a real VFS NAC track rendered by the installed engine.audio
// provider, never an OS/beep API or unrelated procedural ambient effect.
#include "window_startup_logos.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/audio.hpp>
#include <algorithm>
#include <array>
#include <optional>
#include <sstream>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace northstarcpp::startup_logos {
namespace fs=std::filesystem;

// The native NAC and this analysis use the same decoded MP3 PCM timebase.
// GPU reactivity samples are interpolated between 20ms bins; the soundtrack
// is never processed or changed at run time.
struct AudioReactiveFrame {
    float loudness=0.f;
    float playhead_progress=0.f;
    std::array<float,3> onset_progress{.14f,.385f,.63f};
    bool audio_locked=false;
};

struct AudioEnvelope {
    std::uint32_t interval_ms=0;
    std::uint32_t duration_ms=0;
    std::array<std::uint32_t,3> onset_ms{};
    std::vector<std::uint8_t> levels;

    static AudioEnvelope parse(std::string const& json) {
        if(json.empty() || json.size()>32768)
            throw std::invalid_argument("Startup audio analysis exceeds size limit");
        boost::property_tree::ptree root;
        std::istringstream stream(json);
        boost::property_tree::read_json(stream,root);
        if(root.get<std::uint32_t>("version")!=1 ||
           root.get<std::string>("source")!="boot/logo.mp3" ||
           root.get<std::string>("source_nac")!="boot/logo.nac")
            throw std::invalid_argument("Unexpected boot audio analysis format/source");
        AudioEnvelope r;
        r.interval_ms=root.get<std::uint32_t>("interval_ms");
        r.duration_ms=root.get<std::uint32_t>("duration_ms");
        if(r.interval_ms<5 || r.interval_ms>100 ||
           r.duration_ms<1000 || r.duration_ms>20000)
            throw std::invalid_argument("Invalid audio analysis sample clock");
        auto const& onsets=root.get_child("ripple_onsets_ms");
        if(onsets.size()!=3)throw std::invalid_argument("Require exactly three audio rises");
        std::size_t o=0;
        for(auto const& item:onsets) {
            if(!item.first.empty())
                throw std::invalid_argument("Ripple onsets must be an array");
            r.onset_ms[o++]=item.second.get_value<std::uint32_t>();
        }
        if(r.onset_ms[0]>=r.onset_ms[1] ||
           r.onset_ms[1]>=r.onset_ms[2] ||
           r.onset_ms[2]>=r.duration_ms ||
           r.onset_ms[1]-r.onset_ms[0]<150 ||
           r.onset_ms[2]-r.onset_ms[1]<150)
            throw std::invalid_argument("Audio rise times invalid or overlapping");
        auto const& values=root.get_child("levels");
        if(values.size()>4096 ||
           values.size()!=(r.duration_ms+r.interval_ms-1)/r.interval_ms)
            throw std::invalid_argument("Audio analysis sample count mismatch");
        r.levels.reserve(values.size());
        for(auto const& item:values) {
            if(!item.first.empty())
                throw std::invalid_argument("Audio analysis levels must be an array");
            auto val=item.second.get_value<int>();
            if(val<0 || val>255)
                throw std::invalid_argument("Audio RMS sample outside [0,255]");
            r.levels.push_back(static_cast<std::uint8_t>(val));
        }
        return r;
    }
    float level_at(std::uint32_t ms) const noexcept {
        if(levels.empty() || !interval_ms || ms>=duration_ms)return 0.f;
        float const offset=float(ms)/float(interval_ms);
        auto i=std::min(static_cast<std::size_t>(offset),levels.size()-1);
        auto j=std::min(i+1,levels.size()-1);
        float a=std::clamp(offset-float(i),0.f,1.f);
        return (float(levels[i])+(float(levels[j])-float(levels[i]))*a)/255.f;
    }
};

class AudioPlayback final {
public:
    AudioPlayback(fs::path const& project, fs::path const& shared,
                  fs::path const& index={},fs::path const& data={}) {
        if(!shared.empty() && fs::is_directory(shared))
            assets_.mount_directory("",shared,-100);
        if(!index.empty()) {
            assets_.mount_archive("",index,data.empty()?index:data,100);
        } else if(!project.empty() && fs::is_directory(project/"assets")) {
            assets_.mount_directory("",project/"assets",100);
        }
    }
    void load_reactivity(std::string const& path) {
        if(path.empty())return;
        if(!safe_envelope(path))
            throw std::invalid_argument("Unsafe audio-reactive VFS metadata path");
        auto const bytes=assets_.read(path);
        auto const json=std::string(bytes.begin(),bytes.end());
        envelope_=AudioEnvelope::parse(json);
    }
    AudioReactiveFrame reactivity(std::uint32_t timeline_ms,
                                  std::uint32_t card_start_ms,
                                  std::uint32_t card_duration_ms) const noexcept {
        AudioReactiveFrame result;
        if(!envelope_ || !card_duration_ms)return result;
        auto const& env=*envelope_;
        auto const playhead=timeline_ms>audio_start_ms_?
            timeline_ms-audio_start_ms_:0u;
        result.audio_locked=audio_started_;
        if(!audio_started_)return result;
        result.loudness=env.level_at(playhead);
        result.playhead_progress=std::clamp(
            float(playhead)/float(card_duration_ms),0.f,1.f);
        for(std::size_t i=0;i<3;++i) {
            float const offset=static_cast<float>(audio_start_ms_)+
                static_cast<float>(env.onset_ms[i])-
                static_cast<float>(card_start_ms);
            result.onset_progress[i]=std::clamp(
                offset/float(card_duration_ms),0.f,1.f);
        }
        return result;
    }
    std::uint32_t audio_start_ms()const noexcept{return audio_start_ms_;}

    AudioPlayback(AudioPlayback const&)=delete;
    AudioPlayback& operator=(AudioPlayback const&)=delete;
    ~AudioPlayback() noexcept { stop(); }

    void tick(std::uint32_t now_ms,std::vector<AudioCue> const& due) {
        const auto dispatch_started=Clock::now();
        if(!due.empty()&&!engine_) {
            engine_=std::make_unique<AudioEngine>();
            if(!engine_->supports_voices())
                throw std::runtime_error(
                    "Startup NAC timeline requires engine.audio voices ABI 2");
        }
        if(!engine_)return;
        for(auto const& cue:due) {
            // A lag spike must not emit old sounds out of sync with the logo.
            if(now_ms>=static_cast<std::uint64_t>(cue.at_ms)+cue.duration_ms)
                continue;
            if(!safe_audio(cue.asset))
                throw std::invalid_argument("Unsafe startup NAC VFS path");
            if(assets_.size(cue.asset)>16u*1024u*1024u)
                throw std::length_error("Startup NAC cue exceeds 16 MiB");
            auto const bytes=assets_.read(cue.asset);
            NorthStarAudioVoiceOptions options{};
            options.struct_size=sizeof(options);
            options.gain=0.f;
            options.looping=0;
            options.spatial=0; // Audio-logo is non-spatial; it has no world entity
            auto const id=engine_->play_nac_track(
                bytes,cue.track_id,options);
            if(id) {
                if(!audio_started_) {
                    // The audio device/voice may need time to initialize.
                    // Anchor the visible ripple clock at the actual accepted
                    // voice start, not the earlier bootstrap timer tick.
                    const auto driver_delay=std::chrono::duration_cast<
                        std::chrono::milliseconds>(
                        Clock::now()-dispatch_started).count();
                    audio_start_ms_=now_ms+
                        static_cast<std::uint32_t>(
                            std::clamp<std::int64_t>(driver_delay,0,1000));
                    audio_started_=true;
                }
                voices_.push_back({id,cue.at_ms,cue.duration_ms,
                                  cue.fade_in_ms,cue.fade_out_ms,cue.gain});
            }
        }
        for(auto it=voices_.begin();it!=voices_.end();) {
            const auto age=now_ms>it->start_ms?now_ms-it->start_ms:0u;
            if(age>=it->duration_ms) {
                try {engine_->stop_voice(it->id);}catch(...) {}
                it=voices_.erase(it);
                continue;
            }
            float envelope=1.f;
            if(it->fade_in_ms)
                envelope=std::min(envelope,float(age)/it->fade_in_ms);
            if(it->fade_out_ms)
                envelope=std::min(envelope,
                    float(it->duration_ms-age)/it->fade_out_ms);
            const auto gain=it->gain*std::clamp(envelope,0.f,1.f);
            try {
                engine_->set_voice_gain(it->id,gain);
                ++it;
            } catch(std::exception const&) {
                // Finished one-shots may already have been retired by audio.
                it=voices_.erase(it);
            }
        }
        const float dt=now_ms>=previous_ms_?
            std::min(float(now_ms-previous_ms_)/1000.f,.1f):0.f;
        previous_ms_=now_ms;
        engine_->update(dt);
    }
    void stop() noexcept {
        if(engine_) {
            for(auto const& voice:voices_) {
                try {engine_->stop_voice(voice.id);}catch(...) {}
            }
        }
        voices_.clear();
        engine_.reset();
    }
    std::size_t active_voice_count()const noexcept{return voices_.size();}
private:
    struct PlayingVoice {
        NorthStarAudioVoiceId id=0;
        std::uint32_t start_ms=0,duration_ms=0;
        std::uint32_t fade_in_ms=0,fade_out_ms=0;
        float gain=.35f;
    };
    AssetManager assets_;
    std::unique_ptr<AudioEngine> engine_;
    std::vector<PlayingVoice> voices_;
    std::uint32_t previous_ms_=0;
    std::uint32_t audio_start_ms_=0;
    bool audio_started_=false;
    std::optional<AudioEnvelope> envelope_;
};
} // namespace northstarcpp::startup_logos
