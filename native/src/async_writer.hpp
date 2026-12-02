#pragma once
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
namespace cc {
// Single producer, single consumer. Limits include the item being written.
// No silently discarded packets: saturation or sink failure fails the recording.
template<class T> class AsyncWriter {
    struct Entry {T item;size_t bytes;};
public:
    struct Stats {size_t peak_bytes=0,peak_items=0,written=0;double write_max_ms=0,submit_max_ms=0;};
    using Sink=std::function<void(T&)>;
private:
    const size_t byte_limit_,item_limit_;
    Sink sink_;std::mutex m_;std::condition_variable cv_;std::deque<Entry> queue_;
    size_t bytes_=0,items_=0;bool closing_=false,aborting_=false;std::exception_ptr error_;Stats stats_;
    std::thread thread_;
    void run() noexcept {try{for(;;){
        std::unique_lock lock(m_);cv_.wait(lock,[&]{return closing_||aborting_||!queue_.empty();});
        if(aborting_||(closing_&&queue_.empty()))return;
        Entry entry=std::move(queue_.front());queue_.pop_front();lock.unlock();
        auto start=std::chrono::steady_clock::now();sink_(entry.item);
        auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        // Release packet memory before allowing another submission.
        {T done=std::move(entry.item);}
        lock.lock();bytes_-=entry.bytes;--items_;++stats_.written;stats_.write_max_ms=std::max(stats_.write_max_ms,ms);lock.unlock();cv_.notify_all();
    }}catch(...){std::lock_guard lock(m_);error_=std::current_exception();closing_=true;queue_.clear();cv_.notify_all();}}
    void check_locked(){if(error_)std::rethrow_exception(error_);if(closing_||aborting_)throw std::runtime_error("MP4 writer closed");}
public:
    AsyncWriter(size_t bytes,size_t items,Sink sink):byte_limit_(bytes),item_limit_(items),sink_(std::move(sink)){
        if(!bytes||!items||!sink_)throw std::invalid_argument("invalid writer limits");
        thread_=std::thread([this]{run();});
    }
    AsyncWriter(const AsyncWriter&)=delete;AsyncWriter& operator=(const AsyncWriter&)=delete;
    ~AsyncWriter(){ {std::lock_guard lock(m_);aborting_=true;queue_.clear();}cv_.notify_all();if(thread_.joinable())thread_.join(); }
    void submit(T item,size_t bytes,std::chrono::milliseconds timeout=std::chrono::milliseconds(1500)){
        auto start=std::chrono::steady_clock::now();std::unique_lock lock(m_);check_locked();
        if(bytes>byte_limit_)throw std::runtime_error("MP4 packet exceeds queue byte limit");
        if(!cv_.wait_for(lock,timeout,[&]{return error_||closing_||aborting_||(bytes<=byte_limit_-bytes_&&items_<item_limit_);}))throw std::runtime_error("MP4 writer queue saturated");
        check_locked();queue_.push_back({std::move(item),bytes});bytes_+=bytes;++items_;
        stats_.peak_bytes=std::max(stats_.peak_bytes,bytes_);stats_.peak_items=std::max(stats_.peak_items,items_);
        stats_.submit_max_ms=std::max(stats_.submit_max_ms,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());lock.unlock();cv_.notify_all();
    }
    Stats finish(){ {std::lock_guard lock(m_);closing_=true;}cv_.notify_all();if(thread_.joinable())thread_.join();std::lock_guard lock(m_);if(error_)std::rethrow_exception(error_);return stats_; }
};
}
