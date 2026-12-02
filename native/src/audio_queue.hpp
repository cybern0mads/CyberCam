#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <deque>
#include <mutex>
#include <vector>
namespace cc {
// Thread-safe bounded timeline buffer. Sample positions are relative to the
// capture origin; missing ranges are explicitly zero-filled, not time-shifted.
class AudioQueue {
    struct Block {int64_t first;std::vector<int16_t> pcm;};
    std::mutex lock_;std::deque<Block> queue_;size_t queued_=0,capacity_;
public:
    explicit AudioQueue(size_t capacity=144000):capacity_(capacity){}
    size_t push(int64_t first,const int16_t *pcm,size_t n){std::lock_guard lock(lock_);size_t dropped=0;
        if(n>capacity_){dropped=n-capacity_;pcm+=dropped;first+=int64_t(dropped);n=capacity_;}
        while(queued_+n>capacity_&&!queue_.empty()){queued_-=queue_.front().pcm.size();dropped+=queue_.front().pcm.size();queue_.pop_front();}
        if(n){queue_.push_back({first,std::vector<int16_t>(pcm,pcm+n)});queued_+=n;}return dropped;}
    size_t read_at(int64_t start,int16_t *out,size_t n){std::fill(out,out+n,0);std::lock_guard lock(lock_);size_t copied=0;int64_t end=start+int64_t(n);
        while(!queue_.empty()){auto &b=queue_.front();int64_t be=b.first+int64_t(b.pcm.size());if(b.first>=end)break;
            auto lo=std::max(start,b.first),hi=std::min(end,be);if(hi>lo){std::copy_n(b.pcm.begin()+(lo-b.first),size_t(hi-lo),out+(lo-start));copied+=size_t(hi-lo);}if(be>end)break;queued_-=b.pcm.size();queue_.pop_front();}return copied;}
    int64_t available_end(){std::lock_guard lock(lock_);return queue_.empty()?0:queue_.back().first+int64_t(queue_.back().pcm.size());}
};
}
