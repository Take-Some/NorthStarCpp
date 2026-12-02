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
    std::optional<std::array<float,3>> spectral;
};

struct AudioEnvelope {
    std::string source_nac;
    std::uint32_t track_id=0;
    std::uint32_t interval_ms=0;
    std::uint32_t duration_ms=0;
    std::array<std::uint32_t,3> onset_ms{};
    std::vector<std::uint8_t> levels;
    std::array<std::vector<std::uint8_t>,3> bands;

    static AudioEnvelope parse(std::string const& json) {
        if(json.empty() || json.size()>32768)
            throw std::invalid_argument("Startup audio analysis exceeds size limit");
        boost::property_tree::ptree root;
        std::istringstream stream(json);
        boost::property_tree::read_json(stream,root);
        if(root.get<std::uint32_t>("version")!=1)
            throw std::invalid_argument("Unexpected startup audio analysis format");
        AudioEnvelope r;
        r.source_nac=root.get<std::string>("source_nac");
        r.track_id=root.get<std::uint32_t>("track_id",
            r.source_nac=="boot/logo.nac"?3942835354u:0u);
        if(!safe_audio(r.source_nac)||!r.track_id)
            throw std::invalid_argument("Invalid startup analysis NAC identity");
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
        if(auto spectral=root.get_child_optional("spectral_bands")) {
            const std::array<char const*,3> names{"low","mid","high"};
            for(std::size_t b=0;b<names.size();++b) {
                auto const& samples=spectral->get_child(names[b]);
                if(samples.size()!=r.levels.size())
                    throw std::invalid_argument("Spectral audio sample count mismatch");
                for(auto const& item:samples) {
                    auto val=item.second.get_value<int>();
                    if(!item.first.empty()||val<0||val>255)
                        throw std::invalid_argument("Invalid spectral audio sample");
                    r.bands[b].push_back(static_cast<std::uint8_t>(val));
                }
            }
        }
        return r;
    }
    float level_at(std::uint32_t ms) const noexcept {return sample(levels,ms);}
    std::optional<std::array<float,3>> bands_at(std::uint32_t ms) const noexcept {
        if(bands[0].empty())return std::nullopt;
        return std::array<float,3>{sample(bands[0],ms),sample(bands[1],ms),
                                   sample(bands[2],ms)};
    }
private:
    float sample(std::vector<std::uint8_t> const& levels,
                 std::uint32_t ms) const noexcept {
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
                                  std::uint32_t card_duration_ms,
                                  bool device_timeline=false) const noexcept {
        AudioReactiveFrame result;
        if(!envelope_ || !card_duration_ms)return result;
        auto const& env=*envelope_;
        auto const anchor=device_timeline?master_cue_at_:audio_start_ms_;
        auto const playhead=timeline_ms>anchor?timeline_ms-anchor:0u;
        result.audio_locked=audio_started_;
        if(!audio_started_)return result;
        result.loudness=env.level_at(playhead);
        result.spectral=env.bands_at(playhead);
        result.playhead_progress=std::clamp(
            (float(timeline_ms)-float(card_start_ms)-
             float(device_timeline?0u:audio_start_ms_))/float(card_duration_ms),
            0.f,1.f);
        for(std::size_t i=0;i<3;++i) {
            float const offset=static_cast<float>(anchor)+
                static_cast<float>(env.onset_ms[i])-
                static_cast<float>(card_start_ms);
            result.onset_progress[i]=std::clamp(
                offset/float(card_duration_ms),0.f,1.f);
        }
        return result;
    }
    std::uint32_t audio_start_ms()const noexcept{return audio_start_ms_;}
    // A long, zero-origin authored NAC soundtrack may drive the whole intro.
    // Returned milliseconds are derived from played source frames, not from
    // queued/mixed PCM. Nullopt means the driver cannot supply a sample clock.
    // Preserve the authored silent tail after the last source frame.
    std::optional<std::uint32_t> device_timeline_ms(Clock::time_point now) noexcept {
        if(!engine_||!master_voice_)return std::nullopt;
        const auto cursor=engine_->voice_clock(master_voice_);
        if(!cursor)return std::nullopt;
        if(cursor->finished) {
            if(!master_finished_at_)master_finished_at_=now;
            const auto tail=std::chrono::duration_cast<std::chrono::milliseconds>(
                now-*master_finished_at_).count();
            return master_cue_end_+static_cast<std::uint32_t>(
                std::clamp<std::int64_t>(tail,0,180000));
        }
        const auto ms=cursor->played_frames*1000ull/cursor->source_rate;
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(
            master_cue_end_,master_cue_at_+master_offset_ms_+ms));
    }

    AudioPlayback(AudioPlayback const&)=delete;
    AudioPlayback& operator=(AudioPlayback const&)=delete;
    ~AudioPlayback() noexcept { stop(); }

    // Rebuild active voices from the absolute timeline position. The PCM
    // frame offset is calculated from each source's own sample rate.
    void seek(std::uint32_t now_ms,std::vector<AudioCue> const& all,
              std::uint32_t audition_limit_ms=0) {
        stop();
        previous_ms_=now_ms;
        audio_started_=false;
        audio_start_ms_=0;
        std::vector<AudioCue> active;
        for(auto const& cue:all)
            if(cue.at_ms<=now_ms &&
               std::uint64_t(now_ms)<std::uint64_t(cue.at_ms)+cue.duration_ms)
                active.push_back(cue);
        tick(now_ms,active,audition_limit_ms);
    }
    void tick(std::uint32_t now_ms,std::vector<AudioCue> const& due,
              std::uint32_t audition_limit_ms=0) {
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
            auto const offset=now_ms-cue.at_ms;
            auto remaining=cue.duration_ms-offset;
            if(audition_limit_ms)remaining=std::min(remaining,audition_limit_ms);
            auto const id=engine_->play_nac_track_at_ms(
                bytes,cue.track_id,options,offset,remaining);
            if(id) {
                if(!audio_started_) {
                    // The audio device/voice may need time to initialize.
                    // Anchor the visible ripple clock at the actual accepted
                    // voice start, not the earlier bootstrap timer tick.
                    const auto driver_delay=std::chrono::duration_cast<
                        std::chrono::milliseconds>(
                        Clock::now()-dispatch_started).count();
                    audio_start_ms_=offset?cue.at_ms:now_ms+
                        static_cast<std::uint32_t>(
                            std::clamp<std::int64_t>(driver_delay,0,1000));
                    audio_started_=true;
                }
                if(!master_voice_ && envelope_ && cue.at_ms==0 &&
                   cue.asset==envelope_->source_nac && cue.track_id==envelope_->track_id &&
                   cue.duration_ms+100u>=envelope_->duration_ms && !audition_limit_ms) {
                    master_voice_=id;
                    master_cue_at_=cue.at_ms;
                    master_cue_end_=cue.at_ms+cue.duration_ms;
                    master_offset_ms_=offset;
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
        master_voice_=0;
        master_finished_at_.reset();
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
    NorthStarAudioVoiceId master_voice_=0;
    std::uint32_t master_cue_at_=0,master_cue_end_=0,master_offset_ms_=0;
    std::optional<Clock::time_point> master_finished_at_;
};
} // namespace northstarcpp::startup_logos
