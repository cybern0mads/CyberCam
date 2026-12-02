#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
namespace cc {
inline constexpr std::array<std::string_view,4> audio_profiles{"RAW","STANDARD","VOICE","OUTDOOR"};
inline constexpr std::array<unsigned,5> audio_gains{0,6,12,18,99}; // 99 = profile default
inline constexpr std::array<unsigned,4> profile_gains{0,12,18,6};
inline constexpr std::array<unsigned,4> audio_volumes{25,50,75,100};
inline unsigned effective_gain(unsigned profile,unsigned gain){return gain==99?profile_gains.at(profile):gain;}
// Block peak limiter, instant attack and smooth release. No system mixer changes.
// RAW at default gain is unprocessed; it may retain input clipping.
class AudioDSP {
    float gain_, envelope_=1; bool limit_;
public:
    AudioDSP(unsigned profile,unsigned gain,bool limiter):gain_(std::pow(10.f,float(effective_gain(profile,gain))/20.f)),limit_(limiter){}
    void process(const int16_t *src,float *dst,size_t n){
        constexpr float ceiling=0.89125094f; // -1 dBFS
        for(size_t i=0;i<n;i+=240){size_t count=std::min<size_t>(240,n-i);float peak=0;
            for(size_t j=0;j<count;++j)peak=std::max(peak,std::abs(float(src[i+j])/32768.f*gain_));
            float target=limit_&&peak>ceiling?ceiling/peak:1.f;
            if(target<envelope_)envelope_=target;else envelope_+=0.09516f*(target-envelope_);
            for(size_t j=0;j<count;++j)dst[i+j]=std::clamp(float(src[i+j])/32768.f*gain_*envelope_,limit_?-ceiling:-1.f,limit_?ceiling:1.f);
        }
    }
};
inline unsigned audio_meter(float peak){return peak<=0?0:unsigned(std::clamp((20.f*std::log10(peak)+60.f)/60.f*100.f,0.f,100.f));}
inline int64_t audio_sample_index(int64_t us){return int64_t(std::llround(double(us)*0.048));}
inline int64_t audio_source_end(int64_t base,int64_t mic_first,int64_t video_end){return audio_sample_index(base-mic_first)+audio_sample_index(video_end);}
// 16.67 fps requires about 2.81 AAC blocks per frame; four allows catch-up.
inline constexpr unsigned live_audio_block_limit=4;
inline constexpr unsigned audio_tail_wait_ms=500;
inline bool audio_drain_allowed(bool final,unsigned blocks){return final||blocks<live_audio_block_limit;}
}
