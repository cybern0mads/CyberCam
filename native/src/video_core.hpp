#pragma once
#include "core.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
namespace cc {
// Uniform playback clock, independent of real capture intervals.
inline int64_t lapse_pts(uint64_t index,unsigned fps){if(!fps)throw std::invalid_argument("zero playback fps");return int64_t(index*1000000ULL/fps);}
// Sample at most one frame per deadline; skip missed intervals rather than burst.
struct LapseClock {
    int64_t next=0; bool armed=false;
    void reset(){armed=false;next=0;}
    bool due(int64_t now,int64_t interval){if(interval<=0)throw std::invalid_argument("invalid interval");if(!armed){armed=true;next=now;}if(now<next)return false;next+=((now-next)/interval+1)*interval;return true;}
};
// sYCC full-range camera input -> standard limited-range YUV420 H.264.
inline uint8_t video_sample(uint8_t x,bool luma){return uint8_t(16+(unsigned(x)*(luma?219:224)+127)/255);}
inline void video_plane(const Plane &p,unsigned w,unsigned h,uint8_t *dst,size_t stride,bool rotate,bool luma){
    for(unsigned y=0;y<h;++y){const auto *src=p.data+size_t(rotate?h-1-y:y)*p.stride;auto *out=dst+size_t(y)*stride;
        unsigned x=0;
#if defined(__aarch64__)
        auto k=vdupq_n_u16(luma?219:224),bias=vdupq_n_u16(128);auto offset=vdup_n_u8(16);
        for(;x+16<=w;x+=16){auto a=vld1q_u8(src+(rotate?w-x-16:x));if(rotate){a=vrev64q_u8(a);a=vextq_u8(a,a,8);}auto conv=[&](uint8x8_t v){auto t=vaddq_u16(vmulq_u16(vmovl_u8(v),k),bias);t=vaddq_u16(t,vshrq_n_u16(t,8));return vadd_u8(vshrn_n_u16(t,8),offset);};vst1q_u8(out+x,vcombine_u8(conv(vget_low_u8(a)),conv(vget_high_u8(a))));}
#endif
        for(;x<w;++x)out[x]=video_sample(src[rotate?w-1-x:x],luma);}
}
// Collect Annex-B SPS/PPS (including start codes) for the MP4 codec parameters.
inline std::vector<uint8_t> avc_headers(const uint8_t *data,size_t size){
    auto prefix=[&](size_t i)->size_t{if(i+4<=size&&data[i]==0&&data[i+1]==0&&data[i+2]==0&&data[i+3]==1)return 4;if(i+3<=size&&data[i]==0&&data[i+1]==0&&data[i+2]==1)return 3;return 0;};
    std::vector<uint8_t> result;bool sps=false,pps=false;size_t i=0;
    while(i<size){size_t n=prefix(i);if(!n){++i;continue;}size_t a=i+n,j=a;while(j<size&&!prefix(j))++j;if(a<j){unsigned type=data[a]&31;if((type==7&&!sps)||(type==8&&!pps)){result.insert(result.end(),{0,0,0,1});result.insert(result.end(),data+a,data+j);sps|=type==7;pps|=type==8;}}i=j;}
    if(!sps||!pps)return {};
    return result;
}
}
