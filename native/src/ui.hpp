#pragma once
#include "settings.hpp"
#include <linux/input-event-codes.h>
namespace cc {
inline const uint16_t aurora_bg=color(16,24,32),aurora_card=color(30,43,54),aurora_mint=color(119,230,210),aurora_text=color(240,244,245),aurora_muted=color(145,166,180),aurora_red=color(255,89,100);
inline void aurora_pill(Canvas &c,unsigned x,unsigned y,unsigned w,unsigned h,unsigned radius=5){c.rounded(x,y,w,h,radius,color(10,18,25),220);}
inline std::string short_size(unsigned w,unsigned h){if(w==1920&&h==1080)return "1080P";if(w==1280&&h==720)return "720P";if(w==3280)return "8MP";if(w==2304)return "4MP";return std::to_string(w)+"X"+std::to_string(h);}

inline void tile(Canvas &c,unsigned x,unsigned y,unsigned w,unsigned h,std::string_view label,bool active,bool enabled=true){c.rounded(x,y,w,h,4,active?aurora_mint:aurora_card);if(active&&w>4&&h>4)c.rounded(x+1,y+1,w-2,h-2,3,color(36,75,73));c.text(x+5,y+(h-7)/2,label,enabled?(active?aurora_mint:aurora_text):aurora_muted);}

inline const char *mode_name(Mode m){return m==Mode::Photo?"PHOTO":m==Mode::Video?"VIDEO":m==Mode::Lapse?"TIMELAPSE":"GIF";}
inline constexpr std::array main_labels{"1 PHOTO","2 GIF","3 VIDEO","4 TIMELAPSE","G GALLERY","9 SETTINGS"};
inline constexpr std::array main_modes{Mode::Photo,Mode::Gif,Mode::Video,Mode::Lapse};
inline constexpr const char *photo_action(bool saving){return saving?"SAVING":"6 CAPTURE";}
inline void main_menu(Canvas &c,unsigned x,unsigned w,Mode m,bool dynamic){for(unsigned i=0;i<main_labels.size();++i){if(!dynamic&&(i==1||i>=4))continue;tile(c,x,20+i*16,w,15,main_labels[i],i<main_modes.size()&&m==main_modes[i]);}}
inline constexpr unsigned menu_arrow(unsigned key){switch(key){case KEY_F:return KEY_UP;case KEY_Z:return KEY_LEFT;case KEY_X:return KEY_DOWN;case KEY_C:return KEY_RIGHT;default:return key;}}
inline constexpr unsigned mode_move(unsigned index,unsigned key){switch(menu_arrow(key)){case KEY_LEFT:return index%2?index-1:index;case KEY_RIGHT:return index%2?index:index+1;case KEY_UP:return index>=2?index-2:index;case KEY_DOWN:return index+2<main_labels.size()?index+2:index;default:return index;}}
inline void mode_menu(Canvas &c,Mode m,unsigned selected=6){if(selected>=main_labels.size())selected=unsigned(std::find(main_modes.begin(),main_modes.end(),m)-main_modes.begin());auto mint=color(111,240,205);c.rect(0,0,c.w,c.h,aurora_bg);c.rect(0,0,c.w,23,color(17,31,46));c.text(9,8,"CYBERCAM / SELECT MODE",mint);unsigned w=(c.w-24)/2;for(unsigned i=0;i<main_labels.size();++i)tile(c,8+(i%2)*(w+8),29+(i/2)*35,w,29,main_labels[i],i==selected);c.text(8,c.h-10,"ARROWS MOVE  ENTER OPEN  0 BACK",mint);}
inline constexpr unsigned settings_count=25;
inline std::string interval_seconds(unsigned ms){
    auto s=std::to_string(ms/1000); unsigned remainder=ms%1000;
    if(remainder){auto f=std::to_string(1000+remainder).substr(1);while(f.back()=='0')f.pop_back();s+="."+f;}return s+"S";
}
inline std::string elapsed_clock(unsigned seconds){
    auto pad=[](unsigned x){return (x<10?std::string("0"):std::string{})+std::to_string(x);};
    return pad(seconds/3600)+":"+pad(seconds/60%60)+":"+pad(seconds%60);
}
inline void recording_overlay(Canvas &c,Mode mode,bool preparing,bool finalizing,unsigned elapsed,unsigned frames,unsigned width,unsigned height,unsigned interval,unsigned playback,unsigned fps,std::string_view notice,bool mic,unsigned level){
    const unsigned edge=5,bar=c.w-2*edge;aurora_pill(c,edge,edge,bar,21);c.rounded(edge+6,edge+7,7,7,3,elapsed%2?aurora_red:color(220,65,80));
    c.text(edge+17,edge+7,preparing?"WAIT":finalizing?"SAVE":"REC",aurora_red);
    c.text(edge+52,edge+4,elapsed_clock(elapsed),aurora_text,2);
    auto count="F:"+std::to_string(frames);c.right_text(c.w-edge-7,edge+7,count,aurora_mint);
    auto mode_label=mode==Mode::Lapse?"TIMELAPSE":"VIDEO";aurora_pill(c,edge,c.h-47,76,17);c.text(edge+6,c.h-42,mode_label,aurora_text);
    aurora_pill(c,c.w-edge-64,c.h-47,64,17);c.rounded(c.w-edge-57,c.h-42,7,7,2,aurora_red);c.text(c.w-edge-44,c.h-42,finalizing?"WAIT":"6 STOP",aurora_text);
    aurora_pill(c,edge,c.h-25,bar,20);auto left=short_size(width,height)+" | ";
    if(mode==Mode::Lapse){left+=interval_seconds(interval)+" | "+std::to_string(playback)+"FPS";auto tenths=playback?uint64_t(frames)*10/playback:0;auto out="OUT "+std::to_string(tenths/10)+"."+std::to_string(tenths%10)+"S";c.right_text(c.w-edge-6,c.h-18,out,aurora_mint);}
    else{left+=std::to_string(fps)+"FPS";if(mic){c.right_text(c.w-edge-6,c.h-18,"MIC",aurora_mint);c.rounded(c.w-edge-74,c.h-18,46,6,3,aurora_card);c.rounded(c.w-edge-74,c.h-18,46*std::min(100u,level)/100,6,3,aurora_mint);}}
    c.text(edge+6,c.h-18,left,aurora_mint);if(!notice.empty()){auto n=std::string(notice.substr(0,(c.w-22)/6));aurora_pill(c,edge,31,bar,17);c.text(edge+6,36,n,aurora_text);}
}
inline std::string setting_value(const Settings &s,Mode m,unsigned i){switch(i){case 0:return s.size(m);case 1:return std::string(filter_names.at(s.filter));case 2:return std::to_string(s.quality);case 3:return s.bitrate?std::to_string(s.bitrate/1000000)+" MBPS":"AUTO";case 4:return interval_seconds(s.interval);case 5:return std::to_string(s.playback)+" FPS";case 6:return std::to_string(s.brightness)+"%";case 7:return s.save_original?"ON":"OFF";case 8:return std::to_string(s.strength)+"%";case 9:return s.grid?"ON":"OFF";case 10:return s.microphone?"ON":"OFF";case 11:return s.timer?std::to_string(s.timer)+" SEC":"OFF";case 12:return std::to_string(s.burst)+" SHOTS";case 13:return s.zoom==150?"1.5X":std::to_string(s.zoom/100)+"X";case 14:return s.stamp?"ON":"OFF";case 15:return std::to_string(int(s.ev)-2)+" EV";case 16:return std::array<const char*,4>{"AUTO","DAYLIGHT","CLOUDY","TUNGSTEN"}.at(s.wb);case 17:return s.shutter?"ON":"OFF";case 18:return std::string(audio_profiles.at(s.audio_profile));case 19:return s.audio_gain==99?"PROFILE":std::to_string(s.audio_gain)+" DB";case 20:return s.audio_limiter?"ON":"OFF";case 21:return std::to_string(s.playback_volume)+"%";case 22:return sound_styles.at(s.sound_style);case 23:return std::to_string(s.sound_volume)+"%";case 24:return s.lapse_shutter?"ON":"OFF";default:return "";}}
enum class SettingsKey { None, Up, Down, Previous, Next };
inline SettingsKey settings_key(unsigned key){switch(menu_arrow(key)){case KEY_UP:case KEY_W:case KEY_8:return SettingsKey::Up;case KEY_DOWN:case KEY_S:case KEY_TAB:case KEY_2:return SettingsKey::Down;case KEY_LEFT:case KEY_A:case KEY_4:return SettingsKey::Previous;case KEY_RIGHT:case KEY_D:case KEY_6:case KEY_ENTER:return SettingsKey::Next;default:return SettingsKey::None;}}
inline unsigned settings_move(unsigned selected,SettingsKey key){return key==SettingsKey::Up?(selected+settings_count-1)%settings_count:key==SettingsKey::Down?(selected+1)%settings_count:selected;}
inline unsigned settings_visible(unsigned h){return std::clamp(h>65?(h-65)/20:1u,1u,settings_count);}
inline unsigned settings_top(unsigned selected,unsigned visible){return selected>=visible?selected-visible+1:0;}
inline void settings_menu(Canvas &c,const Settings &s,Mode m,unsigned selected){auto mint=color(111,240,205),paper=color(230,241,242);c.rect(0,0,c.w,c.h,aurora_bg);c.rounded(4,2,c.w-8,20,5,aurora_card);c.text(8,7,std::string("SETTINGS / ")+mode_name(m),mint);c.text(c.w-45,7,std::to_string(selected+1)+"/"+std::to_string(settings_count),mint);constexpr std::array labels{"RESOLUTION","LOOK","JPEG QUALITY","VIDEO BITRATE","LAPSE INTERVAL","LAPSE PLAYBACK","BRIGHTNESS","SAVE ORIGINAL","LOOK STRENGTH","GRID","MICROPHONE","SELF TIMER","BURST","DIGITAL ZOOM","DATE STAMP","EXPOSURE EV","WHITE BALANCE","CAMERA SOUNDS","AUDIO PROFILE","MIC GAIN","AUDIO LIMITER","PLAYBACK VOL","SOUND STYLE","SOUND VOLUME","LAPSE SOUND"};auto visible=settings_visible(c.h),top=settings_top(selected,visible);for(unsigned j=0;j<visible;++j){unsigned i=top+j,y=25+j*20;c.rounded(7,y,c.w-22,18,4,i==selected?color(36,98,91):aurora_card);c.text(12,y+5,labels[i],paper);auto v=setting_value(s,m,i);if(v=="ON"||v=="OFF"){bool on=v=="ON";c.rounded(c.w-49,y+4,26,10,5,on?aurora_mint:aurora_muted);c.rounded(c.w-(on?32:47),y+5,8,8,4,aurora_bg);}else c.right_text(c.w-25,y+5,v,mint);}unsigned track=visible*20;unsigned thumb=track*visible/settings_count;c.rect(c.w-9,25,3,track,color(50,70,82));c.rect(c.w-9,25+track*top/settings_count,3,thumb,mint);c.text(8,c.h-27,"UP/DOWN MOVE  F/X OR FN ARROWS",paper);c.text(8,c.h-13,"LEFT/RIGHT CHANGE   0 BACK",paper);}
// Category-ordered list; stable IDs preserve existing saved preferences.
inline constexpr std::array<unsigned,selectable_filter_count> look_order{0,1,6,18,2,3,7,12,23,27,14,8,10,16,20,26,9,11,13,15,24,17,19,21,22,25};
inline const char* look_category(unsigned index){return index<4?"CLASSIC":index<11?"RETRO GAMING":index<16?"ANALOG FILM":index<21?"CYBERPUNK":"EXPERIMENTAL";}
inline void looks_menu(Canvas &c,unsigned selected,unsigned applied){auto mint=color(111,240,205),paper=color(230,241,242);c.rect(0,0,c.w,c.h,aurora_bg);c.text(8,7,std::string("LOOKS / ")+look_category(selected),mint);c.text(c.w-48,7,std::to_string(selected+1)+"/"+std::to_string(look_order.size()),mint);unsigned top=selected>=6?selected-5:0;for(unsigned j=0;j<6&&top+j<look_order.size();++j){unsigned i=top+j,id=look_order[i],y=23+j*20;c.rounded(7,y,c.w-14,18,4,i==selected?color(36,98,91):aurora_card);c.text(13,y+5,filter_names[id],paper);if(id==applied)c.text(c.w-45,y+5,"ON",mint);}c.text(8,c.h-18,"UP/DOWN MOVE  ENTER APPLY  0 BACK",mint);}
}
