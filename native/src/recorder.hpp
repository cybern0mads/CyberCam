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
    Recorder()=default;~Recorder();
    Recorder(const Recorder&)=delete;Recorder&operator=(const Recorder&)=delete;
    void start(unsigned w,unsigned h,unsigned fps,bool rotate,const std::filesystem::path &path,bool timelapse=false,unsigned filter=0,unsigned bitrate=0);
    void stop();void join();
    bool accepts();
    void submit(std::unique_ptr<Owned> frame,int64_t timestamp_us);
    State state()const{return state_.load();}
    unsigned dropped()const{return dropped_.load();}
private:
    struct Item {std::unique_ptr<Owned> frame;int64_t us;};
    std::mutex mutex_;std::condition_variable cv_;std::deque<Item> queue_;std::thread thread_;
    std::atomic<State> state_{State::Idle};std::atomic<unsigned> dropped_{0};bool stop_=false;
    void run(unsigned w,unsigned h,unsigned fps,bool rotate,std::filesystem::path path,bool timelapse,unsigned filter,unsigned bitrate);
};
}
