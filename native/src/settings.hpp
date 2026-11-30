#pragma once
#include "presets.hpp"
#include "filters.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <algorithm>
#include <charconv>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
namespace cc {
enum class Mode { Photo, Lapse, Video, Gif };
inline bool creative_mode(Mode m){return m==Mode::Gif;}
inline constexpr std::array<std::string_view,4> photo_sizes{"640x480","1640x1232","2304x1728","3280x2464"};
inline constexpr std::array<std::string_view,7> movie_sizes{"640x480","960x720","1280x720","1280x960","1440x1080","1640x1232","1920x1080"};
inline constexpr std::array<unsigned,7> intervals{500,1000,2000,5000,10000,30000,60000};
inline constexpr std::array<unsigned,5> playback_rates{10,15,20,24,30};
template<class A,class T> inline bool contains(const A &a,const T &v){return std::find(a.begin(),a.end(),v)!=a.end();}
template<class A,class T> inline auto next_value(const A &a,const T &v){auto i=std::find(a.begin(),a.end(),v);return i==a.end()||++i==a.end()?a.front():*i;}
inline constexpr std::array<unsigned,4> jpeg_qualities{70,80,90,95};
inline constexpr std::array<unsigned,4> bitrates{0,2000000,5000000,8000000};
inline constexpr std::array<unsigned,4> brightnesses{25,50,75,100};
struct Settings {
    std::string photo="1640x1232",video="1280x960",lapse="1280x960",gif="320x240";
    unsigned interval=1000,playback=20,filter=0,quality=90,bitrate=0,brightness=100;
    std::string &size(Mode m){return m==Mode::Photo?photo:m==Mode::Video?video:m==Mode::Lapse?lapse:gif;}
    const std::string &size(Mode m)const{return m==Mode::Photo?photo:m==Mode::Video?video:m==Mode::Lapse?lapse:gif;}
    void cycle(Mode m){if(creative_mode(m))return;auto &s=size(m);s=m==Mode::Photo?next_value(photo_sizes,s):next_value(movie_sizes,s);}
};
inline unsigned read_number(std::string_view s){unsigned n=0;auto r=std::from_chars(s.data(),s.data()+s.size(),n);return r.ec==std::errc{}&&r.ptr==s.data()+s.size()?n:0;}
inline Settings parse_settings(std::istream &in){Settings s;std::string line;while(std::getline(in,line)){auto p=line.find('=');if(p==std::string::npos)continue;auto key=line.substr(0,p),v=line.substr(p+1);if(key=="photo"&&contains(photo_sizes,v))s.photo=v;else if(key=="video"&&contains(movie_sizes,v))s.video=v;else if(key=="lapse"&&contains(movie_sizes,v))s.lapse=v;else if(key=="filter")s.filter=filter_id(v);else if(key=="quality"&&contains(jpeg_qualities,read_number(v)))s.quality=read_number(v);else if(key=="bitrate"&&contains(bitrates,read_number(v)))s.bitrate=read_number(v);else if(key=="brightness"&&contains(brightnesses,read_number(v)))s.brightness=read_number(v);else if(key=="interval"&&contains(intervals,read_number(v)))s.interval=read_number(v);else if(key=="playback"&&contains(playback_rates,read_number(v)))s.playback=read_number(v);}return s;}
inline Settings load_settings(const std::filesystem::path &p){std::ifstream in(p);return parse_settings(in);}
inline void save_settings(const std::filesystem::path &p,const Settings &s){if(!p.parent_path().empty())std::filesystem::create_directories(p.parent_path());std::ostringstream data;data<<"photo="<<s.photo<<"\nvideo="<<s.video<<"\nlapse="<<s.lapse<<"\ninterval="<<s.interval<<"\nplayback="<<s.playback<<"\nfilter="<<filter_names.at(s.filter)<<"\nquality="<<s.quality<<"\nbitrate="<<s.bitrate<<"\nbrightness="<<s.brightness<<"\n";auto text=data.str(),tmp=p.string()+".tmp.XXXXXX";int fd=mkstemp(tmp.data());if(fd<0)throw std::runtime_error("create settings file failed");size_t done=0;while(done<text.size()){auto n=::write(fd,text.data()+done,text.size()-done);if(n<0&&errno==EINTR)continue;if(n<=0)break;done+=size_t(n);}int sync=fsync(fd),closed=close(fd);if(done!=text.size()||sync<0||closed<0||rename(tmp.c_str(),p.c_str())<0){unlink(tmp.c_str());throw std::runtime_error("save settings failed");}}
inline unsigned profile_fps(Mode m,const Preset &p){return p.sensor_w==3280?10:m==Mode::Photo?15:20;}
inline bool needs_lowmem(const Preset &p){return p.sensor_w==3280;}
}
