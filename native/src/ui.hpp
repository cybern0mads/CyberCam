#pragma once
#include "settings.hpp"
#include <linux/input-event-codes.h>
namespace cc {
inline void tile(Canvas &c,unsigned x,unsigned y,unsigned w,unsigned h,std::string_view label,bool active,bool enabled=true){auto outline=active?color(111,240,205):color(50,70,82);c.rect(x+2,y,w-4,h,outline);c.rect(x,y+2,w,h-4,outline);c.rect(x+1,y+2,w-2,h-4,active?color(36,98,91):color(27,36,49));c.rect(x+2,y+1,w-4,h-2,active?color(36,98,91):color(27,36,49));c.text(x+7,y+5,label,enabled?color(230,241,242):color(115,137,145));}
inline const char *mode_name(Mode m){return m==Mode::Photo?"PHOTO":m==Mode::Video?"VIDEO":m==Mode::Lapse?"TIMELAPSE":"GIF";}
inline constexpr std::array main_labels{"1 PHOTO","2 GIF","3 VIDEO","4 TIMELAPSE","G GALLERY","9 SETTINGS"};
inline constexpr std::array main_modes{Mode::Photo,Mode::Gif,Mode::Video,Mode::Lapse};
inline constexpr const char *photo_action(bool saving){return saving?"SAVING":"6 CAPTURE";}
inline void main_menu(Canvas &c,unsigned x,unsigned w,Mode m,bool dynamic){for(unsigned i=0;i<main_labels.size();++i){if(!dynamic&&(i==1||i>=4))continue;tile(c,x,20+i*16,w,15,main_labels[i],i<main_modes.size()&&m==main_modes[i]);}}
inline void mode_menu(Canvas &c,Mode m){auto mint=color(111,240,205);c.rect(0,0,c.w,c.h,color(9,16,28));c.rect(0,0,c.w,23,color(17,31,46));c.text(9,8,"CYBERCAM / SELECT MODE",mint);unsigned w=(c.w-24)/2;for(unsigned i=0;i<main_labels.size();++i)tile(c,8+(i%2)*(w+8),29+(i/2)*35,w,29,main_labels[i],i<main_modes.size()&&m==main_modes[i]);c.text(8,c.h-10,"0 BACK   Q EXIT",mint);}
inline constexpr unsigned settings_count=7;
inline std::string setting_value(const Settings &s,Mode m,unsigned i){switch(i){case 0:return s.size(m);case 1:return std::string(filter_names.at(s.filter));case 2:return std::to_string(s.quality);case 3:return s.bitrate?std::to_string(s.bitrate/1000000)+" MBPS":"AUTO";case 4:return std::to_string(s.interval)+" MS";case 5:return std::to_string(s.playback)+" FPS";case 6:return std::to_string(s.brightness)+"%";default:return "";}}
enum class SettingsKey { None, Up, Down, Previous, Next };
inline SettingsKey settings_key(unsigned key){switch(key){case KEY_UP:case KEY_W:case KEY_8:return SettingsKey::Up;case KEY_DOWN:case KEY_S:case KEY_TAB:case KEY_2:return SettingsKey::Down;case KEY_LEFT:case KEY_A:case KEY_4:return SettingsKey::Previous;case KEY_RIGHT:case KEY_D:case KEY_6:case KEY_ENTER:return SettingsKey::Next;default:return SettingsKey::None;}}
inline unsigned settings_move(unsigned selected,SettingsKey key){return key==SettingsKey::Up?(selected+settings_count-1)%settings_count:key==SettingsKey::Down?(selected+1)%settings_count:selected;}
inline unsigned settings_visible(unsigned h){return std::clamp(h>65?(h-65)/20:1u,1u,settings_count);}
inline unsigned settings_top(unsigned selected,unsigned visible){return selected>=visible?selected-visible+1:0;}
inline void settings_menu(Canvas &c,const Settings &s,Mode m,unsigned selected){auto mint=color(111,240,205),paper=color(230,241,242);c.rect(0,0,c.w,c.h,color(9,16,28));c.rect(0,0,c.w,22,color(17,31,46));c.text(8,7,std::string("SETTINGS / ")+mode_name(m),mint);c.text(c.w-45,7,std::to_string(selected+1)+"/"+std::to_string(settings_count),mint);constexpr std::array labels{"RESOLUTION","LOOK","JPEG QUALITY","VIDEO BITRATE","LAPSE INTERVAL","LAPSE PLAYBACK","BRIGHTNESS"};auto visible=settings_visible(c.h),top=settings_top(selected,visible);for(unsigned j=0;j<visible;++j){unsigned i=top+j,y=25+j*20;c.rect(7,y,c.w-22,18,i==selected?color(36,98,91):color(27,36,49));c.text(12,y+5,labels[i],paper);c.text(c.w/2,y+5,setting_value(s,m,i),mint);}unsigned track=visible*20;unsigned thumb=track*visible/settings_count;c.rect(c.w-9,25,3,track,color(50,70,82));c.rect(c.w-9,25+track*top/settings_count,3,thumb,mint);c.text(8,c.h-27,"W/S OR 8/2 MOVE   TAB NEXT",paper);c.text(8,c.h-13,"A/D OR 4/6 CHANGE   0 BACK",paper);}
}
