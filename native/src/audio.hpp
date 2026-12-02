#pragma once
#include "creative.hpp"
#include <atomic>
#include <chrono>
#include <thread>
#include <poll.h>
#include <iomanip>
#include <sstream>
namespace cc {
inline int64_t audio_clock_us(){return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline std::string audio_env(const char *key,const char *def){const char *v=getenv(key);return v&&*v?v:def;}
inline void shutter_sound()noexcept{try{auto backend=audio_env("CCN_AUDIO_OUTPUT_BACKEND",audio_env("CCN_AUDIO_BACKEND","alsa").c_str());if(backend!="pulse")backend="alsa";if(wait_media(spawn_media({"timeout","3s","ffmpeg","-nostdin","-v","error","-f","lavfi","-i","sine=frequency=1300:sample_rate=48000","-t","0.07","-af","volume=0.20","-ac","1","-f",backend,audio_env("CCN_AUDIO_OUTPUT","default")})))std::cerr<<"SHUTTER_SOUND_UNAVAILABLE\n";}catch(...){std::cerr<<"SHUTTER_SOUND_UNAVAILABLE\n";}}
// Capture disk-backed raw mono PCM on a separate worker. The first received
// samples are timestamped against the same steady clock as the video frames.
// Device buffering and clock drift still require physical A/V sync validation.
class Microphone {
    std::thread worker;std::atomic<bool> stopping{false};pid_t pid=-1;int input=-1,output=-1;
    void run()noexcept{uint8_t buf[8192];while(!stopping){pollfd p{input,POLLIN,0};int r=poll(&p,1,50);if(r<0&&errno==EINTR)continue;if(r<0)break;if(!r)continue;auto n=read(input,buf,sizeof(buf));if(n<0&&(errno==EINTR||errno==EAGAIN))continue;if(n<=0)break;unsigned peak=0;for(ssize_t i=0;i+1<n;i+=2){int sample=int16_t(unsigned(buf[i])|(unsigned(buf[i+1])<<8));peak=std::max(peak,unsigned(std::abs(sample)));}level=std::min(100u,peak*100/32768);if(first_us.load()<0)first_us=audio_clock_us()-int64_t(n)*1000000/96000;size_t done=0;while(done<size_t(n)){auto w=write(output,buf+done,size_t(n)-done);if(w<0&&errno==EINTR)continue;if(w<=0){failed=true;stopping=true;break;}done+=size_t(w);bytes+=size_t(w);}}if(!stopping)failed=true;}
public:
    fs::path raw;std::atomic<int64_t> first_us{-1};std::atomic<size_t> bytes{0};std::atomic<unsigned> level{0};std::atomic<bool> failed{false};
    explicit Microphone(const fs::path &dir,std::string backend=audio_env("CCN_AUDIO_BACKEND","alsa"),std::string device=audio_env("CCN_AUDIO_DEVICE","default")){
        if(backend!="alsa"&&backend!="pulse"&&backend!="lavfi")throw std::runtime_error("invalid audio backend");
        auto t=(dir/".ccn-audio-XXXXXX").string();output=mkstemp(t.data());if(output<0)throw std::runtime_error("cannot create audio spool");raw=t;fcntl(output,F_SETFD,FD_CLOEXEC);int p[2];if(pipe2(p,O_CLOEXEC)<0){close(output);unlink(raw.c_str());throw std::runtime_error("audio pipe failed");}
        std::vector<std::string> args{"ffmpeg","-nostdin","-hide_banner","-loglevel","error"};if(backend=="lavfi")args.push_back("-re");args.insert(args.end(),{"-f",backend,"-i",device,"-vn","-ac","1","-ar","48000","-c:a","pcm_s16le","-flush_packets","1","-f","s16le","pipe:1"});
        try{pid=spawn_media(args,p[1],p[0]);close(p[1]);p[1]=-1;input=p[0];fcntl(input,F_SETFL,fcntl(input,F_GETFL)|O_NONBLOCK);worker=std::thread(&Microphone::run,this);}catch(...){if(p[1]>=0)close(p[1]);close(p[0]);if(pid>0){kill(pid,SIGKILL);wait_media(pid);}close(output);unlink(raw.c_str());throw;}
    }
    Microphone(const Microphone&)=delete;Microphone& operator=(const Microphone&)=delete;
    void stop()noexcept{stopping=true;if(worker.joinable())worker.join();if(pid>0){kill(pid,SIGKILL);wait_media(pid);pid=-1;}if(input>=0){close(input);input=-1;}if(output>=0){close(output);output=-1;}}
    ~Microphone(){stop();std::error_code ec;fs::remove(raw,ec);}
};
inline std::string audio_seconds(int64_t us){std::ostringstream s;s<<std::fixed<<std::setprecision(6)<<double(us)/1000000;return s.str();}
// Copy the H.264 stream unchanged; encode AAC and align audio onset to video.
// Limit duration to the video clock, padding audio if the source starts late.
inline bool mux_audio(const fs::path &video,const fs::path &raw,const fs::path &out,int64_t offset_us,int64_t duration_us){
    if(duration_us<=0||offset_us>=duration_us||!fs::is_regular_file(raw)||fs::file_size(raw)<1920)return false;
    std::string af=offset_us<0?"atrim=start="+audio_seconds(-offset_us)+",asetpts=PTS-STARTPTS,apad":"adelay="+std::to_string(offset_us/1000)+":all=1,apad";
    std::vector<std::string> a{"ffmpeg","-nostdin","-hide_banner","-loglevel","error","-y","-i",video.string(),"-f","s16le","-ar","48000","-ac","1","-i",raw.string(),"-map","0:v:0","-map","1:a:0","-c:v","copy","-c:a","aac","-b:a","96k","-af",af,"-t",audio_seconds(duration_us),"-f","mp4",out.string()};
    return wait_media(spawn_media(a))==0&&fs::is_regular_file(out)&&fs::file_size(out)>0;
}
}
