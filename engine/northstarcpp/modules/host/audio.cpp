#include <algorithm>
// NorthStarCpp
// Author: Kayla Verner
// Updated: 2026

#include <northstarcpp/audio.hpp>
#include <northstarcpp/nac.hpp>
#include "module_loader.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace northstarcpp {

struct AudioOutput::State {
    Module module{NORTHSTARCPP_CAPABILITY_AUDIO};
    NorthStarAudioApi const& api = *module.query<NorthStarAudioApi>(NORTHSTARCPP_AUDIO_ABI);
    void* audio = nullptr;

    State()
    {
        audio = api.create();
        if (!audio)
            throw module.error("Cannot create audio output");
    }

    ~State() { api.destroy(audio); }
};

AudioOutput::AudioOutput() : state(std::make_unique<State>()) {}
AudioOutput::~AudioOutput() = default;
std::string AudioOutput::provider_name() const { return state->module.provider(); }

void AudioOutput::play(NorthStarPcm16 const& pcm)
{
    if (!state->api.play(state->audio, &pcm))
        throw state->module.error("Cannot play PCM audio");
}

void AudioOutput::stop() { state->api.stop(state->audio); }

struct AudioEngine::State {
    // Destruction order is important: the context is destroyed while the module
    // (and its DLL) is still loaded.
    Module module;
    NorthStarAudioApi const& api;
    NorthStarAudioVoicesApi const* voices;
    NorthStarAudioEnvironmentApi const* environment;
    NorthStarAudioClockApi const* clock;
    void* audio = nullptr;

    explicit State(std::string preferred_provider)
        : module(NORTHSTARCPP_CAPABILITY_AUDIO, std::move(preferred_provider)),
          api(*module.query<NorthStarAudioApi>(NORTHSTARCPP_AUDIO_ABI)),
          voices(module.query_extension<NorthStarAudioVoicesApi>(
              NORTHSTARCPP_AUDIO_VOICES_ABI)),
          environment(module.query_extension<NorthStarAudioEnvironmentApi>(
              NORTHSTARCPP_AUDIO_ENVIRONMENT_ABI)),
          clock(module.query_extension<NorthStarAudioClockApi>(
              NORTHSTARCPP_AUDIO_CLOCK_ABI))
    {
        // ABI-2 is required by runtime audio: single-stream providers would
        // cut gunshots, shell impacts and overlapping music.
        if(!voices)
            throw std::runtime_error(
                "engine.audio requires multivoice provider ABI 2");
        audio = api.create();
        if (!audio)
            throw module.error("Cannot create audio engine");
    }

    ~State() { if (audio) api.destroy(audio); }
};

AudioEngine::AudioEngine(std::string preferred_provider)
    : state(std::make_unique<State>(std::move(preferred_provider))) {}
AudioEngine::~AudioEngine() = default;

std::string AudioEngine::provider_name() const { return state->module.provider(); }
bool AudioEngine::supports_voices() const noexcept { return state->voices != nullptr; }
bool AudioEngine::supports_device_clock() const noexcept {return state->clock!=nullptr;}
std::optional<NorthStarAudioVoiceClock> AudioEngine::voice_clock(
    NorthStarAudioVoiceId voice) const noexcept {
    NorthStarAudioVoiceClock result{};
    result.struct_size=sizeof(result);
    if(!voice||!state->clock||!state->clock->get_voice_clock||
       !state->clock->get_voice_clock(state->audio,voice,&result)||
       !result.source_rate)return std::nullopt;
    return result;
}
bool AudioEngine::supports_environment_filter() const noexcept {
    return state->environment != nullptr;
}
bool AudioEngine::set_underwater(float wet) {
    if(!std::isfinite(wet) || wet<0.f || wet>1.f)
        throw std::invalid_argument("Underwater wet must be within [0,1]");
    if(!state->environment)return false;
    if(!state->environment->set_underwater(state->audio,wet))
        throw state->module.error("Cannot update underwater audio filter");
    return true;
}

void AudioEngine::play(NorthStarPcm16 const& pcm)
{
    if (!state->api.play(state->audio, &pcm))
        throw state->module.error("Cannot play PCM audio");
}

void AudioEngine::stop() { state->api.stop(state->audio); }

namespace {
void require_voices(NorthStarAudioVoicesApi const* api)
{
    if (!api)
        throw std::runtime_error(
            "Selected engine.audio provider does not implement optional voices ABI 2");
}
void require_gain(float gain)
{
    if (!std::isfinite(gain) || gain < 0.0f)
        throw std::invalid_argument("Audio gain must be finite and nonnegative");
}
} // namespace

NorthStarAudioVoiceId AudioEngine::play_voice(
    NorthStarPcm16 const& pcm, NorthStarAudioVoiceOptions const& options)
{
    require_voices(state->voices);
    require_gain(options.gain);
    if (options.struct_size < sizeof(NorthStarAudioVoiceOptions))
        throw std::invalid_argument("Invalid audio voice options size");
    if (!pcm.samples || !pcm.frames || !pcm.sample_rate || !pcm.channels)
        throw std::invalid_argument("Invalid PCM audio data");
    auto const id = state->voices->play_voice(state->audio, &pcm, &options);
    if (!id)
        throw state->module.error("Cannot start audio voice");
    return id;
}

NorthStarAudioVoiceId AudioEngine::play_pcm_range(
    NorthStarPcm16 const& pcm,std::uint64_t first_frame,
    std::uint64_t frame_count,NorthStarAudioVoiceOptions const& options)
{
    if(!pcm.samples || !pcm.channels || !pcm.sample_rate ||
       first_frame>=pcm.frames || frame_count==0 ||
       frame_count>std::uint64_t(pcm.frames)-first_frame)
        throw std::out_of_range("Invalid PCM source frame range");
    NorthStarPcm16 slice{
        pcm.samples+std::size_t(first_frame)*pcm.channels,
        static_cast<std::uint32_t>(frame_count),pcm.sample_rate,pcm.channels};
    return play_voice(slice,options);
}
NorthStarAudioVoiceId AudioEngine::play_nac_track(
    std::vector<std::uint8_t> const& nac_bytes,std::uint32_t track_id,
    NorthStarAudioVoiceOptions options)
{
    return play_nac_track_at_ms(nac_bytes,track_id,options,0);
}
NorthStarAudioVoiceId AudioEngine::play_nac_track_at_ms(
    std::vector<std::uint8_t> const& nac_bytes,std::uint32_t track_id,
    NorthStarAudioVoiceOptions options,std::uint64_t offset_ms,
    std::uint64_t limit_ms)
{
    require_voices(state->voices);
    std::vector<nac::Track> tracks;
    std::string error;
    if (!nac::decode(nac_bytes, tracks, error))
        throw std::runtime_error("Cannot decode NAC: " + error);
    for (auto const& track : tracks) {
        if (track.id != track_id) continue;
        auto const frames = track.samples.size() / track.channels;
        if (track.looping && (track.loop_start != 0 ||
            (track.loop_end != 0 && track.loop_end != frames)))
            throw std::runtime_error("NAC custom loop regions require a newer audio ABI");
        if (track.looping) options.looping = 1;
        NorthStarPcm16 pcm{track.samples.data(),
            static_cast<std::uint32_t>(frames),track.sample_rate,track.channels};
        if(offset_ms>UINT64_MAX/track.sample_rate ||
           (limit_ms && limit_ms>UINT64_MAX/track.sample_rate))
            throw std::out_of_range("PCM time exceeds supported range");
        auto first=offset_ms*track.sample_rate/1000u;
        if(first>=frames)return 0; // seek after this source's natural end
        auto count=std::uint64_t(frames)-first;
        if(limit_ms)count=std::min(count,std::max<std::uint64_t>(
            1,limit_ms*track.sample_rate/1000u));
        if(first || limit_ms)options.looping=0;
        return play_pcm_range(pcm,first,count,options);
    }
    throw std::runtime_error("NAC track ID not found");
}

void AudioEngine::stop_voice(NorthStarAudioVoiceId voice)
{
    require_voices(state->voices);
    if (!voice || !state->voices->stop_voice(state->audio, voice))
        throw state->module.error("Cannot stop audio voice");
}

void AudioEngine::set_voice_gain(NorthStarAudioVoiceId voice, float gain)
{
    require_voices(state->voices);
    require_gain(gain);
    if (!voice || !state->voices->set_voice_gain(state->audio, voice, gain))
        throw state->module.error("Cannot change audio voice gain");
}

void AudioEngine::set_voice_position(NorthStarAudioVoiceId voice,
                                     NorthStarAudioVector3 position)
{
    require_voices(state->voices);
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
        throw std::invalid_argument("Invalid audio voice position");
    if (!voice || !state->voices->set_voice_position(state->audio, voice, position))
        throw state->module.error("Cannot change audio voice position");
}

void AudioEngine::set_listener(NorthStarAudioListener const& listener)
{
    require_voices(state->voices);
    if (listener.struct_size < sizeof(NorthStarAudioListener))
        throw std::invalid_argument("Invalid audio listener size");
    if (!state->voices->set_listener(state->audio, &listener))
        throw state->module.error("Cannot update audio listener");
}

void AudioEngine::update(float delta_seconds)
{
    require_voices(state->voices);
    if (!std::isfinite(delta_seconds) || delta_seconds < 0.0f)
        throw std::invalid_argument("Audio update delta must be finite and nonnegative");
    state->voices->update(state->audio, delta_seconds);
}

} // namespace northstarcpp
