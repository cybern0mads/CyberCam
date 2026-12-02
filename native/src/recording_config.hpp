#pragma once
#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
#include <ctime>
namespace cc {
inline int recording_value(const char *name,const char *value,int fallback,int alternate){
    if(!value||!*value)return fallback;
    std::string_view s(value);int n=0;auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||(n!=fallback&&n!=alternate))throw std::runtime_error(std::string(name)+" must be "+std::to_string(fallback)+" or "+std::to_string(alternate));
    return n;
}
inline unsigned capture_buffer_ms(){return unsigned(recording_value("CCN_AUDIO_BUFFER_MS",std::getenv("CCN_AUDIO_BUFFER_MS"),600,120));}
inline unsigned video_queue_capacity(){return unsigned(recording_value("CCN_VIDEO_QUEUE",std::getenv("CCN_VIDEO_QUEUE"),4,6));}
inline int mic_nice_request(){return recording_value("CCN_MIC_NICE",std::getenv("CCN_MIC_NICE"),0,-5);}
inline constexpr unsigned capture_period_us=30000;
inline double thread_cpu_ms(){timespec t{};if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)!=0)return -1;return double(t.tv_sec)*1000+double(t.tv_nsec)/1e6;}
}
