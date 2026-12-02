#include "native_mixer.hpp"
#include <northstarcpp/nac.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace northstarcpp::native_audio {
namespace {
bool finite(NorthStarAudioVector3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
float dot(NorthStarAudioVector3 a, NorthStarAudioVector3 b) {
    return a.x*b.x + a.y*b.y + a.z*b.z;
}
NorthStarAudioVector3 sub(NorthStarAudioVector3 a, NorthStarAudioVector3 b) {
    return {a.x-b.x, a.y-b.y, a.z-b.z};
}
NorthStarAudioVector3 cross(NorthStarAudioVector3 a, NorthStarAudioVector3 b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
NorthStarAudioVector3 normalized(NorthStarAudioVector3 v) {
    auto const length = std::sqrt(dot(v,v));
    return length > 0.00001f ? NorthStarAudioVector3{v.x/length,v.y/length,v.z/length}
                             : NorthStarAudioVector3{1,0,0};
}
std::int16_t saturate(float sample) {
    const auto clamped = std::max(-1.f,std::min(1.f,sample));
    return static_cast<std::int16_t>(std::lrint(clamped * 32767.f));
}
} // namespace

Mixer::Voice* Mixer::find(std::uint64_t id) {
    for (auto& v : voices_) if (v.id == id) return &v;
    return nullptr;
}

Mixer::PreparedPcm Mixer::prepare(NorthStarPcm16 const& pcm) {
    if(!pcm.samples || !pcm.frames ||
       pcm.sample_rate<8000u || pcm.sample_rate>192000u ||
       (pcm.channels!=1u&&pcm.channels!=2u))
        throw std::invalid_argument("NorthStar Audio: invalid PCM format");
    const auto bytes=std::uint64_t(pcm.frames)*pcm.channels*sizeof(std::int16_t);
    if(bytes>nac::max_pcm_bytes)
        throw std::invalid_argument("NorthStar Audio: PCM exceeds mixer capacity");
    PreparedPcm prepared{};
    prepared.frames=pcm.frames;prepared.rate=pcm.sample_rate;
    prepared.channels=pcm.channels;
    prepared.samples.assign(pcm.samples,
        pcm.samples+std::size_t(pcm.frames)*pcm.channels);
    return prepared;
}
std::uint64_t Mixer::play(NorthStarPcm16 const& pcm,
                          NorthStarAudioVoiceOptions const& options) {
    return play(prepare(pcm),options);
}
std::uint64_t Mixer::play(PreparedPcm&& pcm,
                          NorthStarAudioVoiceOptions const& opt) {
    if(!pcm.frames || !pcm.rate || (pcm.channels!=1u&&pcm.channels!=2u) ||
       pcm.samples.size()!=std::size_t(pcm.frames)*pcm.channels ||
       !std::isfinite(opt.gain) || opt.gain<0.f || opt.gain>8.f ||
       !finite(opt.position) || opt.struct_size<sizeof(opt))
        throw std::invalid_argument("NorthStar Audio: invalid prepared voice");
    const auto required=std::uint64_t(pcm.samples.size())*sizeof(std::int16_t);
    std::uint64_t used=0;
    for(auto const& v:voices_)used+=v.pcm.size()*sizeof(std::int16_t);
    // Never interrupt existing one-shot audio to admit a newer sound.
    if(used+required>nac::max_pcm_bytes || voices_.size()>=max_voices)
        return 0;
    Voice v{};
    v.id=next_id_++;
    if(!next_id_)next_id_=1;
    v.rate=pcm.rate;v.channels=pcm.channels;v.frames=pcm.frames;
    v.gain=opt.gain;v.looping=opt.looping!=0;
    v.spatial=opt.spatial!=0;v.long_range=opt.spatial==2u;v.pos=opt.position;
    v.pcm=std::move(pcm.samples); // O(1) under the real-time mixer lock.
    clocks_[v.id%clocks_.size()]={v.id,mixed_frames_,v.rate,v.frames,v.looping};
    voices_.push_back(std::move(v));
    return voices_.back().id;
}

bool Mixer::stop(std::uint64_t id) {
    auto const it = std::find_if(voices_.begin(),voices_.end(),
        [id](Voice const& v){return v.id==id;});
    if (it == voices_.end()) return false;
    auto& stamp=clocks_[id%clocks_.size()];
    if(stamp.id==id)stamp={}; // Explicitly cancelled, not naturally finished.
    voices_.erase(it);
    return true;
}
void Mixer::stop_all() noexcept { voices_.clear(); clocks_.fill({}); }
bool Mixer::voice_clock(std::uint64_t id,std::uint64_t played,
                       NorthStarAudioVoiceClock& result) const noexcept {
    if(!id)return false;
    auto const& stamp=clocks_[id%clocks_.size()];
    if(stamp.id!=id || !stamp.rate)return false;
    played=std::min(played,mixed_frames_);
    const auto elapsed=played>stamp.start?played-stamp.start:0u;
    const auto frames=elapsed/sample_rate*stamp.rate+
        (elapsed%sample_rate)*stamp.rate/sample_rate;
    result={sizeof(result),stamp.rate,
        stamp.looping?frames:std::min<std::uint64_t>(frames,stamp.frames),
        played>=stamp.start?1u:0u,
        !stamp.looping&&frames>=stamp.frames?1u:0u};
    return true;
}
bool Mixer::gain(std::uint64_t id, float amount) {
    if (!std::isfinite(amount) || amount < 0 || amount > 8) return false;
    if (auto* v = find(id)) { v->gain = amount; return true; }
    return false;
}
bool Mixer::position(std::uint64_t id, NorthStarAudioVector3 p) {
    if (!finite(p)) return false;
    if (auto* v = find(id)) { v->pos = p; return true; }
    return false;
}
bool Mixer::listener(NorthStarAudioListener const& l) {
    if (l.struct_size < sizeof(l) || !finite(l.position) ||
        !finite(l.forward) || !finite(l.up) ||
        dot(l.forward,l.forward) < 0.0001f || dot(l.up,l.up) < 0.0001f ||
        dot(cross(l.forward,l.up), cross(l.forward,l.up)) < 0.0001f)
        return false;
    listener_ = l;
    return true;
}

bool Mixer::set_underwater(float wet) noexcept {
    if(!std::isfinite(wet) || wet<0.f || wet>1.f)return false;
    underwater_target_=wet;
    return true;
}
void Mixer::mix(std::int16_t* output, std::uint32_t frames) {
    if (!output || frames > block_frames)
        throw std::invalid_argument("NorthStar Audio: block larger than 256 frames");
    std::array<float, block_frames * 2> accum{};
    auto const forward=normalized(listener_.forward);
    auto const right=normalized(cross(forward,listener_.up));
    auto const up=normalized(cross(right,forward));
    for (auto& voice : voices_) {
        float gl = voice.gain, gr = voice.gain, pan = 0.f;
        const bool measured=hrtf_enabled_&&voice.spatial;
        if (voice.spatial) {
            auto const relative = sub(voice.pos, listener_.position);
            float const dist = std::sqrt(dot(relative,relative));
            // Physical distance attenuation; binaural delay/head-shadow is
            // applied per sample below. This is not a measured HRTF dataset.
            // Atmospheric events travel kilometres: wavefront pressure decays
            // approximately as 1/r. Do not reuse near-field contact falloff.
            float const atten = voice.long_range ?
                1.f / (1.f + dist / 1000.f) :
                1.f / (1.f + 0.08f * dist * dist);
            pan = dist > 0.0001f ?
                std::clamp(dot(relative,right) / dist,-1.f,1.f) : 0.f;
            gl = voice.gain * atten * std::sqrt(1.f-.85f*pan);
            gr = voice.gain * atten * std::sqrt(1.f+.85f*pan);
            if(measured){
                constexpr float degrees=57.295779513f;
                const float az=std::atan2(dot(relative,right),dot(relative,forward))*degrees;
                const float el=dist>.0001f?std::asin(std::clamp(dot(relative,up)/dist,-1.f,1.f))*degrees:0.f;
                voice.binaural.begin(az,el);
                gl=gr=voice.gain*atten;
            }
        }
        // Simple interaural-time difference (about 0.6ms at full lateral
        // azimuth), plus single-pole far-ear head shadow. No allocations.
        const auto itd = unsigned(std::clamp(std::lround(
            std::abs(pan)*0.00060f*float(sample_rate)),0l,32l));
        auto const step = double(voice.rate) / double(sample_rate);
        for (std::uint32_t frame = 0; frame < frames; ++frame) {
            if (voice.cursor >= voice.frames) {
                if (!voice.looping) {
                    if(!measured||voice.binaural.tail>=hrtf::taps-1)break;
                    auto ears=voice.binaural.process(0.f,float(frame+1)/float(frames));
                    accum[std::size_t(frame)*2]+=ears[0]*gl;
                    accum[std::size_t(frame)*2+1]+=ears[1]*gr;
                    ++voice.binaural.tail;
                    continue;
                }
                voice.cursor = std::fmod(voice.cursor,double(voice.frames));
            }
            auto const i0 = std::uint32_t(voice.cursor);
            auto const i1 = i0 + 1 < voice.frames ? i0 + 1 :
                (voice.looping ? std::uint32_t(voice.loop_start) : i0);
            auto const frac = float(voice.cursor - i0);
            auto sample = [&](std::uint32_t f, std::uint32_t ch) {
                return float(voice.pcm[std::size_t(f)*voice.channels + ch]) / 32768.f;
            };
            auto const a = sample(i0,0)*(1.f-frac) + sample(i1,0)*frac;
            float l=a, r=a;
            if (voice.channels == 2) {
                auto const second=sample(i0,1)*(1.f-frac)+sample(i1,1)*frac;
                if (voice.spatial) l=r=(a+second)*0.5f;
                else r=second;
            }
            if(measured) {
                const auto ears=voice.binaural.process((l+r)*.5f,float(frame+1)/float(frames));
                l=ears[0];r=ears[1];
            }else if(voice.spatial) {
                auto constexpr ring=64u;
                const float mono=(l+r)*.5f;
                voice.ear_delay[voice.ear_cursor]=mono;
                const unsigned past=(voice.ear_cursor+ring-itd)%ring;
                const float far=voice.ear_delay[past];
                const float alpha=std::clamp(1.f-std::abs(pan)*.72f,.28f,1.f);
                if(pan>0.f) {
                    voice.shadow_left+=alpha*(far-voice.shadow_left);
                    l=voice.shadow_left;
                    r=mono;
                }else if(pan<0.f) {
                    voice.shadow_right+=alpha*(far-voice.shadow_right);
                    r=voice.shadow_right;
                    l=mono;
                }
                voice.ear_cursor=(voice.ear_cursor+1u)%ring;
            }
            accum[std::size_t(frame)*2] += l*gl;
            accum[std::size_t(frame)*2+1] += r*gr;
            voice.cursor += step;
        }
    }
    voices_.erase(std::remove_if(voices_.begin(),voices_.end(),
        [this](Voice const& v){return !v.looping && v.cursor >= v.frames &&
            (!hrtf_enabled_||!v.spatial||v.binaural.tail>=hrtf::taps-1);}),voices_.end());
    // One shared underwater bus DSP: filtered high frequencies and narrowed
    // stereo field. Smooth the wet amount per sample to prevent clicks.
    for(std::uint32_t i=0;i<frames;++i) {
        underwater_wet_+=(underwater_target_-underwater_wet_)*.0013f;
        const float wet=std::clamp(underwater_wet_,0.f,1.f);
        const float hz=18000.f*(1.f-wet)+850.f*wet;
        const float alpha=1.f-std::exp(-6.2831853f*hz/float(sample_rate));
        const float left=accum[2u*i],right=accum[2u*i+1u];
        underwater_lp_l_+=alpha*(left-underwater_lp_l_);
        underwater_lp_r_+=alpha*(right-underwater_lp_r_);
        const float width=1.f-.58f*wet;
        const float mono=(underwater_lp_l_+underwater_lp_r_)*.5f;
        const float filtered_l=mono+width*(underwater_lp_l_-mono);
        const float filtered_r=mono+width*(underwater_lp_r_-mono);
        accum[2u*i]=left*(1.f-wet)+filtered_l*wet;
        accum[2u*i+1u]=right*(1.f-wet)+filtered_r*wet;
    }
    // Mixing many independent voices can exceed 0 dBFS even when every
    // individual PCM stream is valid. Hard clamping produced harsh audible
    // crackle on gunshots/metal impacts. Apply one stereo-linked peak limiter
    // before PCM16 quantization to preserve spatial balance and transients.
    float peak=0.f;
    for(std::size_t i=0;i<std::size_t(frames)*2;++i)
        peak=std::max(peak,std::abs(accum[i]));
    const auto target=peak>.94f ? .94f/peak : 1.f;
    if(target<output_gain_)
        output_gain_=target; // sample block lookahead: no clipping on attack
    else {
        // 140ms release, so closely spaced gunshots don't make the gain pump.
        const float decay=std::exp(-float(frames)/
            (float(sample_rate)*.14f));
        output_gain_=target+(output_gain_-target)*decay;
    }
    for(std::size_t i=0;i<std::size_t(frames)*2;++i)
        output[i]=saturate(accum[i]*output_gain_);
    mixed_frames_+=frames;
}
} // namespace northstarcpp::native_audio
