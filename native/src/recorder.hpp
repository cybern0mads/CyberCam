#pragma once
#include "core.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <memory>
namespace cc {
class Recorder {
public:
    enum class State { Idle,Starting,Recording,Stopping,Failed };
    enum class Audio { Off, Starting, Active, Unavailable };
    Recorder()=default;~Recorder();
    Recorder(const Recorder&)=delete;Recorder&operator=(const Recorder&)=delete;
    void start(unsigned w,unsigned h,unsigned fps,bool rotate,const std::filesystem::path &path,bool timelapse=false,unsigned filter=0,unsigned bitrate=0,unsigned strength=100,bool microphone=true,unsigned profile=1,unsigned gain=99,bool limiter=true);
    void stop();void join();
    bool accepts();
    bool submit(std::unique_ptr<Owned> frame,int64_t timestamp_us);
    State state()const{return state_.load();}
    unsigned audio_level()const{return audio_level_.load();}
    Audio audio()const{return audio_.load();}
    unsigned dropped()const{return dropped_.load();}
    unsigned encoded()const{return encoded_.load();}
private:
    struct Item {std::unique_ptr<Owned> frame;int64_t us;};
    unsigned queue_capacity_=4; // Set before each recording; guarded by mutex_.
    unsigned queue_peak_=0; // Protected by mutex_.
    std::mutex mutex_;std::condition_variable cv_;std::deque<Item> queue_;std::thread thread_;
    std::atomic<unsigned> audio_level_{0};std::atomic<Audio> audio_{Audio::Off};std::atomic<State> state_{State::Idle};std::atomic<unsigned> dropped_{0},encoded_{0};bool stop_=false;
    void run(unsigned w,unsigned h,unsigned fps,bool rotate,std::filesystem::path path,bool timelapse,unsigned filter,unsigned bitrate,unsigned strength,bool microphone,unsigned profile,unsigned gain,bool limiter);
};
}
