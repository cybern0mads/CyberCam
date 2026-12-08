#pragma once
#include "creative.hpp"
#include <atomic>
#include <chrono>
#include <thread>
#include <poll.h>
#include <iomanip>
#include <sstream>
#include <cmath>
namespace cc {
inline int64_t audio_clock_us(){return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline std::string audio_env(const char *key,const char *def){const char *v=getenv(key);return v&&*v?v:def;}
enum class Cue { Photo, VideoStart, VideoStop, LapseStart, LapseStop, GifStart, GifDone, Error, LapseFrame };
struct CueSpec {unsigned low,high,ms;bool click;};
inline CueSpec cue_spec(Cue cue,unsigned style){
    CueSpec s{};switch(cue){case Cue::Photo:s={850,260,95,true};break;case Cue::VideoStart:s={650,1050,180,false};break;case Cue::VideoStop:s={1050,650,180,false};break;case Cue::LapseStart:s={500,1250,240,false};break;case Cue::LapseStop:s={1050,780,220,false};break;case Cue::GifStart:s={1300,1700,75,true};break;case Cue::GifDone:s={820,1350,170,false};break;case Cue::Error:s={330,210,190,false};break;case Cue::LapseFrame:s={800,450,55,true};break;}
    if(style==1){s.low=s.low*5/4;s.high=s.high*5/4;s.click=false;}else if(style==2){s.low=s.low*3/4;s.high=s.high*3/2;}return s;
}
inline std::string cue_source(Cue cue,unsigned style){auto s=cue_spec(cue,style);auto l=std::to_string(s.low),h=std::to_string(s.high);std::string expr;
    if(s.click)expr="(0.55*sin(2*PI*"+l+"*t)+0.3*sin(2*PI*"+h+"*t)+0.15*sin(2*PI*2137*t))*exp(-45*t)*min(1,t*500)";
    else{auto split=std::to_string(double(s.ms)/2000);expr="if(lt(t,"+split+"),sin(2*PI*"+l+"*t)*sin(PI*t/"+split+"),sin(2*PI*"+h+"*t)*sin(PI*(t-"+split+")/"+split+"))";}
    for(size_t pos=0;(pos=expr.find(',',pos))!=std::string::npos;pos+=2)expr.insert(pos,"\\");
    return "aevalsrc="+expr+":s=48000:d="+std::to_string(double(s.ms)/1000);
}
// Generate a short PCM WAV in-process; no per-shot FFmpeg filter startup.
inline std::vector<uint8_t> cue_wav(Cue cue,unsigned style,unsigned volume){
    auto s=cue_spec(cue,style);unsigned count=s.ms*48;std::vector<uint8_t> out;out.reserve(44+2*count);
    auto tag=[&](const char *v){out.insert(out.end(),v,v+4);};
    auto le=[&](uint32_t n,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.push_back(uint8_t(n>>(8*i)));};
    tag("RIFF");le(36+2*count,4);tag("WAVE");tag("fmt ");le(16,4);le(1,2);le(1,2);le(48000,4);le(96000,4);le(2,2);le(16,2);tag("data");le(2*count,4);
    constexpr double pi=3.14159265358979323846;double split=double(s.ms)/2000, gain=0.8*std::min(100u,volume)/100;
    for(unsigned i=0;i<count;++i){double t=double(i)/48000,v;if(s.click){v=(0.55*std::sin(2*pi*s.low*t)+0.3*std::sin(2*pi*s.high*t)+0.15*std::sin(2*pi*2137*t))*std::exp(-30*t)*std::min(1.0,t*500);}else{double dt=t<split?t:t-split;v=std::sin(2*pi*(t<split?s.low:s.high)*dt)*std::sin(pi*dt/split);}le(uint16_t(int16_t(std::clamp(v*gain,-1.0,1.0)*32767)),2);}
    return out;
}
inline std::vector<std::string> cue_routes(std::string backend,bool pulse_available){
    if(backend=="null")return {};
    if(backend=="pulse")return {"pulse","alsa"};
    if(backend=="alsa")return {"alsa","pulse"};
    return pulse_available?std::vector<std::string>{"pulse","alsa"}:std::vector<std::string>{"alsa","pulse"};
}
inline std::string onboard_sink(std::string_view listing){std::istringstream lines{std::string(listing)};std::string line;while(std::getline(lines,line)){std::istringstream fields(line);std::string index,name;fields>>index>>name;auto lower=name;for(char &c:lower)c=char(std::tolower(static_cast<unsigned char>(c)));if(lower.starts_with("alsa_output.platform-sound.")||lower.find("es8389")!=std::string::npos)return name;}return {};}
inline std::string discover_onboard_sink(){int p[2];if(pipe2(p,O_CLOEXEC)<0)return {};pid_t pid=-1;try{pid=spawn_media({"timeout","-k","1s","1s","pactl","list","short","sinks"},p[1],p[0]);}catch(...){close(p[0]);close(p[1]);return {};}close(p[1]);std::string out;char buf[512];while(out.size()<16384){auto n=read(p[0],buf,sizeof buf);if(n<0&&errno==EINTR)continue;if(n<=0)break;out.append(buf,size_t(n));}close(p[0]);return wait_media(pid)==0?onboard_sink(out):std::string{};}
inline bool try_play_cue(Cue cue,unsigned style,unsigned volume)noexcept{
    if(style>=3||!volume)return false;
    std::string path;int fd=-1;
    try{
        auto backend=audio_env("CCN_AUDIO_OUTPUT_BACKEND","");
        auto input=audio_env("CCN_AUDIO_BACKEND","");if(backend.empty()&&input=="null")backend="null";
        if(backend=="null")return false;
        auto device=audio_env("CCN_AUDIO_OUTPUT","");auto runtime=audio_env("XDG_RUNTIME_DIR","");
        bool pulse_available=!audio_env("PULSE_SERVER","").empty()||(!runtime.empty()&&fs::exists(fs::path(runtime)/"pulse/native"));
        auto speaker=(device.empty()&&backend!="alsa")?discover_onboard_sink():std::string{};
        if(!speaker.empty())pulse_available=true;
        std::cout<<"CAMERA_SOUND_CONFIG backend="<<backend<<" device="<<device<<" onboard_sink="<<speaker<<" runtime="<<runtime<<"\n";
        path="/tmp/ccn-cue-XXXXXX";fd=mkstemp(path.data());if(fd<0)throw std::runtime_error("cue temp file");
        auto wav=cue_wav(cue,style,volume);size_t done=0;while(done<wav.size()){auto n=write(fd,wav.data()+done,wav.size()-done);if(n<0&&errno==EINTR)continue;if(n<=0)throw std::runtime_error("cue write");done+=size_t(n);}close(fd);fd=-1;
        auto attempt=[&](const std::string &route,std::vector<std::string> args){try{args.insert(args.begin(),{"timeout","-k","1s","2s"});int rc=wait_media(spawn_media(args));std::cout<<"CAMERA_SOUND_ROUTE cue="<<unsigned(cue)<<" route="<<route<<" status="<<rc<<"\n";return rc==0;}catch(const std::exception &e){std::cerr<<"CAMERA_SOUND_ROUTE_FAILED route="<<route<<" "<<e.what()<<"\n";return false;}};
        bool played=false;
        for(auto &route:cue_routes(backend,pulse_available)){
            // A backend-specific explicit device must not be passed to the other backend.
            auto target=(backend.empty()||backend==route)?device:std::string{};
            if(route=="pulse"){
                if(target.empty()&&!speaker.empty()){if(attempt("paplay-onboard",{"paplay","--device="+speaker,path})||attempt("ffmpeg-pulse-onboard",{"ffmpeg","-nostdin","-v","error","-threads","1","-i",path,"-f","pulse","-device",speaker,"CyberCam"})){played=true;break;}}
                std::vector<std::string> args{"paplay"};if(!target.empty()&&target!="default")args.push_back("--device="+target);args.push_back(path);
                if(attempt("paplay",args)){played=true;break;}
                if(target.empty()&&!runtime.empty()&&fs::exists(fs::path(runtime)/"pipewire-0")&&attempt("pw-play",{"pw-play",path})){played=true;break;}
                std::vector<std::string> ff{"ffmpeg","-nostdin","-v","error","-threads","1","-i",path,"-f","pulse"};if(!target.empty()&&target!="default")ff.insert(ff.end(),{"-device",target});ff.push_back("CyberCam");if(attempt("ffmpeg-pulse",ff)){played=true;break;}
            }else{
                std::vector<std::string> args{"aplay","-q"};if(!target.empty())args.insert(args.end(),{"-D",target});args.push_back(path);
                if(target.empty()&&fs::exists("/proc/asound/ES8389Audio/pcm0p")){const std::string card="plughw:CARD=ES8389Audio,DEV=0";if(attempt("aplay-card",{"aplay","-q","-D",card,path})){played=true;break;}}
                if(attempt("aplay",args)){played=true;break;}
                if(attempt("ffmpeg-alsa",{"ffmpeg","-nostdin","-v","error","-threads","1","-i",path,"-f","alsa",target.empty()?"default":target})){played=true;break;}
                if(target.empty()&&fs::exists("/proc/asound/ES8389Audio/pcm0p")){const std::string card="plughw:CARD=ES8389Audio,DEV=0";if(attempt("aplay-card",{"aplay","-q","-D",card,path})||attempt("ffmpeg-alsa-card",{"ffmpeg","-nostdin","-v","error","-threads","1","-i",path,"-f","alsa",card})){played=true;break;}}
            }
        }
        if(!played)std::cerr<<"CAMERA_SOUND_UNAVAILABLE cue="<<unsigned(cue)<<"\n";
        unlink(path.c_str());return played;
    }catch(...){if(fd>=0)close(fd);if(!path.empty())unlink(path.c_str());std::cerr<<"CAMERA_SOUND_UNAVAILABLE cue="<<unsigned(cue)<<"\n";return false;}
}
inline void play_cue(Cue cue,unsigned style,unsigned volume)noexcept{(void)try_play_cue(cue,style,volume);}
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
