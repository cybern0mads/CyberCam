#pragma once
#include <array>
#include <string_view>
namespace cc {
struct Preset { std::string_view name; unsigned w,h,bitrate,sensor_w,sensor_h; bool experimental; };
// bitrate == 0: still/preview only. Full HD explicitly requests the IMX219
// 1920x1080 sensor mode; 4:3 presets use the proven full-field binned mode.
inline constexpr std::array<Preset,10> presets{{
    {"320x240",320,240,0,1640,1232,false},
    {"640x480",640,480,2000000,1640,1232,false},
    {"960x720",960,720,3000000,1640,1232,false},
    {"1280x720",1280,720,4000000,1640,1232,false},
    {"1280x960",1280,960,5000000,1640,1232,false},
    {"1440x1080",1440,1080,8000000,1640,1232,false},
    {"1640x1232",1640,1232,8000000,1640,1232,true},
    {"1920x1080",1920,1080,8000000,1920,1080,false},
    {"2304x1728",2304,1728,0,3280,2464,false},
    {"3280x2464",3280,2464,0,3280,2464,false}
}};
inline constexpr const Preset* find_preset(std::string_view name){for(const auto &p:presets)if(p.name==name)return &p;return nullptr;}
inline constexpr const Preset* find_preset(unsigned w,unsigned h){for(const auto &p:presets)if(p.w==w&&p.h==h)return &p;return nullptr;}
inline constexpr bool can_record(unsigned w,unsigned h){auto p=find_preset(w,h);return p&&p->bitrate>0;}
}
