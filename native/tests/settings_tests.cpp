#include "settings.hpp"
#include "settings_debounce.hpp"
#include <iostream>
#include <sstream>
#include <filesystem>
static unsigned checks=0;
static void expect(bool b){++checks;if(!b)throw std::runtime_error("settings test failed at check "+std::to_string(checks));}
int main(){using namespace cc;using namespace std::chrono;
    SettingsDebounce d;auto t=SettingsDebounce::Time{};expect(!d.due(t));d.mark(t);expect(d.pending());expect(!d.due(t+milliseconds(999)));d.mark(t+milliseconds(900));expect(!d.due(t+seconds(1)));expect(d.due(t+milliseconds(1900)));d.saved();expect(!d.pending());d.mark(t);for(int i=1;i<=5;++i)d.mark(t+seconds(i));expect(d.due(t+seconds(5)));d.failed(t+seconds(5));expect(!d.due(t+seconds(6)));expect(d.due(t+seconds(7)));d.saved();expect(!d.due(t+seconds(20)));Settings s;expect(s.photo=="1640x1232");expect(s.video=="1280x960");expect(s.lapse=="1280x960");expect(s.playback==20);expect(s.interval==1000);
    s.cycle(Mode::Photo);expect(s.photo=="2304x1728");s.cycle(Mode::Photo);expect(s.photo=="3280x2464");s.cycle(Mode::Photo);expect(s.photo=="640x480");expect(s.video=="1280x960");s.cycle(Mode::Video);expect(s.video=="1440x1080");expect(s.lapse=="1280x960");
    s.cycle(Mode::Lapse);expect(s.lapse=="1440x1080");s.cycle(Mode::Lapse);expect(s.lapse=="1640x1232");s.cycle(Mode::Lapse);expect(s.lapse=="1920x1080");s.cycle(Mode::Lapse);expect(s.lapse=="640x480");
    for(auto n:photo_sizes)expect(find_preset(n)!=nullptr);
    for(auto n:movie_sizes)expect(find_preset(n)&&find_preset(n)->bitrate);
    expect(profile_fps(Mode::Photo,*find_preset("3280x2464"))==10);expect(profile_fps(Mode::Photo,*find_preset("1640x1232"))==15);expect(profile_fps(Mode::Video,*find_preset("1920x1080"))==20);expect(needs_lowmem(*find_preset("2304x1728")));expect(!needs_lowmem(*find_preset("1920x1080")));
    expect(next_value(intervals,60000u)==500);expect(next_value(playback_rates,30u)==10);expect(read_number("20x")==0);expect(read_number("-1")==0);
    std::istringstream broken("photo=1920x1080\nvideo=3280x2464\nlapse=1640x1232\ninterval=-1\nplayback=999\nunknown=foo\n");auto parsed=parse_settings(broken);expect(parsed.photo=="1640x1232");expect(parsed.video=="1280x960");expect(parsed.lapse=="1640x1232");expect(parsed.interval==1000);expect(parsed.playback==20);
    std::string base=(std::filesystem::temp_directory_path()/"cc-settings-test.XXXXXX").string();if(!mkdtemp(base.data()))throw std::runtime_error("mkdtemp failed");auto p=std::filesystem::path(base)/"nested/settings.conf";try{expect(load_settings(p).photo=="1640x1232");s.interval=5000;s.playback=24;s.filter=13;s.quality=95;s.bitrate=8000000;s.brightness=50;save_settings(p,s);auto r=load_settings(p);expect(r.photo==s.photo&&r.video==s.video&&r.lapse==s.lapse);expect(r.interval==5000&&r.playback==24);expect(r.filter==13&&r.quality==95&&r.bitrate==8000000&&r.brightness==50);s.photo="3280x2464";save_settings(p,s);expect(load_settings(p).photo==s.photo);expect(std::filesystem::status(p).permissions()==(std::filesystem::perms::owner_read|std::filesystem::perms::owner_write));}catch(...){std::filesystem::remove_all(base);throw;}std::filesystem::remove_all(base);std::cout<<checks<<" settings checks passed\n";
}
