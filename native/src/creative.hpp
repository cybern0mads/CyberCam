#pragma once
#include "filters.hpp"
#include <filesystem>
#include <fstream>
#include <memory>
#include <chrono>
#include <iostream>
#include <spawn.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <array>
#include <linux/input-event-codes.h>
extern char **environ;
namespace cc {
namespace fs=std::filesystem;
inline pid_t spawn_media(std::vector<std::string> args,int out=-1,int closefd=-1){std::vector<char*> argv;for(auto &s:args)argv.push_back(s.data());argv.push_back(nullptr);posix_spawn_file_actions_t a;int rc=posix_spawn_file_actions_init(&a);if(rc)throw std::runtime_error("spawn setup failed");if(out>=0){posix_spawn_file_actions_adddup2(&a,out,STDOUT_FILENO);posix_spawn_file_actions_addclose(&a,out);}if(closefd>=0)posix_spawn_file_actions_addclose(&a,closefd);pid_t pid=-1;rc=posix_spawnp(&pid,argv[0],&a,nullptr,argv.data(),environ);posix_spawn_file_actions_destroy(&a);if(rc)throw std::runtime_error("cannot launch ffmpeg: "+std::to_string(rc));return pid;}
inline int wait_media(pid_t pid){int status=0;pid_t r;do{r=waitpid(pid,&status,0);}while(r<0&&errno==EINTR);return r==pid&&WIFEXITED(status)?WEXITSTATUS(status):-1;}
inline constexpr unsigned gif_limit=20;
inline void rotate_owned(Owned &f){size_t n=size_t(f.w)*f.h;auto a=f.bytes.begin();std::reverse(a,a+n);std::reverse(a+n,a+n+n/4);std::reverse(a+n+n/4,f.bytes.end());}
struct Creative {
    unsigned w=320,h=240,count=0,filter,strength;bool rotate;fs::path dir,raw,output;
    Creative(const fs::path &root,unsigned look,bool rot,unsigned intensity=100):filter(look),strength(intensity),rotate(rot){fs::create_directories(root);auto tmp=(fs::absolute(root)/".ccn-creative-XXXXXX").string();if(!mkdtemp(tmp.data()))throw std::runtime_error("create capture spool failed");dir=tmp;raw=dir/"frames.yuv";output=fs::absolute(root)/("CCN_GIF_"+dir.filename().string().substr(14)+".gif");}
    size_t frame_bytes()const{return size_t(w)*h*3/2;}
    void add(const Yuv &f){if(count>=gif_limit)throw std::runtime_error("frame limit reached");if(fs::space(dir).available<frame_bytes()+8*1024*1024)throw std::runtime_error("not enough free storage");auto image=preview_filter(f,w,h,filter,strength);if(rotate)rotate_owned(image);std::ofstream out(raw,std::ios::binary|std::ios::app);out.write(reinterpret_cast<const char*>(image.bytes.data()),image.bytes.size());out.close();if(!out){fs::resize_file(raw,size_t(count)*frame_bytes());throw std::runtime_error("capture spool write failed");}++count;}
    void discard(){fs::remove_all(dir);count=0;}
    fs::path finish(unsigned fps=10){if(count<2)throw std::runtime_error("need at least two frames");if(fs::space(dir).available<size_t(count)*frame_bytes()+8*1024*1024)throw std::runtime_error("not enough free storage for export; frames retained at "+dir.string());auto temp=dir/"export.gif";std::vector<std::string> a={"ffmpeg","-nostdin","-hide_banner","-loglevel","error","-y","-threads","1","-protocol_whitelist","file,pipe","-filter_threads","1","-filter_complex_threads","1","-f","rawvideo","-pixel_format","yuv420p","-color_range","pc","-video_size","320x240","-framerate",std::to_string(fps),"-i",raw.string(),"-filter_complex","[0:v]split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=bayer","-loop","0","-threads","1",temp.string()};if(wait_media(spawn_media(a))||!fs::is_regular_file(temp)||fs::file_size(temp)==0)throw std::runtime_error("GIF export failed; frames retained at "+dir.string());if(link(temp.c_str(),output.c_str())<0)throw std::runtime_error("publish GIF failed; frames retained at "+dir.string());auto result=output;discard();return result;}
};
inline bool media_file(const fs::path &p){auto e=p.extension().string();std::transform(e.begin(),e.end(),e.begin(),[](unsigned char c){return char(std::tolower(c));});return e==".jpg"||e==".jpeg"||e==".png"||e==".gif"||e==".mp4";}
inline std::string lower_text(std::string s){std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(std::tolower(c));});return s;}
inline bool gallery_photo(const fs::path &p){auto e=lower_text(p.extension().string());return e==".jpg"||e==".jpeg"||e==".png";}
inline std::string gallery_look(const fs::path &p){
    if(!gallery_photo(p))return {};
    auto stem=lower_text(p.stem().string());
    for(auto name:filter_names){auto suffix="_"+lower_text(std::string(name));std::replace(suffix.begin(),suffix.end(),' ','_');if(stem.size()>suffix.size()&&stem.ends_with(suffix))return std::string(name);}
    return {};
}
inline bool gallery_filtered(const fs::path &p){auto look=gallery_look(p);return !look.empty()&&look!="NORMAL";}
inline std::string photo_group(const fs::path &p){if(!gallery_photo(p))return p.string();auto stem=lower_text(p.stem().string());auto look=gallery_look(p);if(!look.empty())stem.resize(stem.size()-look.size()-1);return p.parent_path().string()+"/"+stem;}
inline bool gallery_pair(const fs::path &a,const fs::path &b){return a!=b&&gallery_photo(a)&&gallery_photo(b)&&photo_group(a)==photo_group(b)&&((gallery_filtered(a)&&gallery_look(b)=="NORMAL")||(gallery_filtered(b)&&gallery_look(a)=="NORMAL"));}
inline bool gallery_lapse(const fs::path &p){return lower_text(p.filename().string()).find("lapse")!=std::string::npos;}
inline std::string gallery_label(const fs::path &p){auto e=lower_text(p.extension().string());if(e==".mp4")return gallery_lapse(p)?"TIMELAPSE":"VIDEO";if(e==".gif")return "GIF";auto look=gallery_look(p);if(look=="NORMAL")return "NORMAL ORIGINAL";if(!look.empty())return look+" FILTERED";return lower_text(p.stem().string()).starts_with("ccn_")?"NORMAL":"PHOTO";}
inline std::string gallery_upper(std::string s){for(char &ch:s)ch=char(std::toupper(static_cast<unsigned char>(ch)));return s;}
inline constexpr std::array<const char*,7> gallery_categories{"ALL","PHOTO","VIDEO","GIF","LAPSE","ORIGINAL","FILTERED"};
inline bool gallery_category_matches(const fs::path &p,unsigned category){auto e=lower_text(p.extension().string());switch(category){case 0:return true;case 1:return gallery_photo(p);case 2:return e==".mp4"&&!gallery_lapse(p);case 3:return e==".gif";case 4:return e==".mp4"&&gallery_lapse(p);case 5:return gallery_photo(p)&&(gallery_look(p)=="NORMAL"||(gallery_look(p).empty()&&lower_text(p.stem().string()).starts_with("ccn_")));case 6:return gallery_filtered(p);default:return false;}}
inline std::vector<fs::path> gallery_files(const std::vector<fs::path> &roots){std::vector<fs::path> out;for(const auto &root:roots){std::error_code ec;if(!fs::is_directory(root,ec))continue;for(fs::directory_iterator it(root,fs::directory_options::skip_permission_denied,ec),end;it!=end&&!ec;it.increment(ec)){auto p=it->path();std::error_code e;if(it->is_symlink(e)||!it->is_regular_file(e)||!media_file(p))continue;out.push_back(fs::absolute(p));}}std::map<std::string,fs::file_time_type> newest;std::map<fs::path,std::string> groups;for(auto &p:out){auto g=photo_group(p);groups[p]=g;std::error_code ec;auto t=fs::last_write_time(p,ec);if(!newest.count(g)||t>newest[g])newest[g]=t;}std::sort(out.begin(),out.end(),[&](auto &a,auto &b){auto &ga=groups.at(a),&gb=groups.at(b);auto ta=newest.at(ga),tb=newest.at(gb);return ta==tb?(ga==gb?(gallery_filtered(a)!=gallery_filtered(b)?gallery_filtered(a):a.string()>b.string()):ga>gb):ta>tb;});out.erase(std::unique(out.begin(),out.end()),out.end());return out;}
inline bool media_has_audio(const fs::path &path){int p[2];if(pipe2(p,O_CLOEXEC)<0)return false;pid_t pid=-1;try{pid=spawn_media({"ffprobe","-v","error","-select_streams","a:0","-show_entries","stream=index","-of","csv=p=0",path.string()},p[1],p[0]);}catch(...){close(p[0]);close(p[1]);return false;}close(p[1]);char buf[64];ssize_t n;do{n=read(p[0],buf,sizeof(buf));}while(n<0&&errno==EINTR);close(p[0]);return wait_media(pid)==0&&n>0;}
inline std::string media_details(const fs::path &p){int pipefd[2];std::string out;if(pipe2(pipefd,O_CLOEXEC)==0){pid_t proc=-1;try{proc=spawn_media({"ffprobe","-v","error","-select_streams","v:0","-show_entries","stream=width,height:format=duration","-of","default=noprint_wrappers=1",p.string()},pipefd[1],pipefd[0]);}catch(...){ }close(pipefd[1]);char buf[256];if(proc>0){for(;;){auto n=read(pipefd[0],buf,sizeof(buf));if(n<0&&errno==EINTR)continue;if(n<=0)break;out.append(buf,size_t(n));if(out.size()>4096)break;}close(pipefd[0]);wait_media(proc);}else close(pipefd[0]);}std::string w,h,d;std::istringstream lines(out);std::string line;while(std::getline(lines,line)){if(line.starts_with("width="))w=line.substr(6);else if(line.starts_with("height="))h=line.substr(7);else if(line.starts_with("duration="))d=line.substr(9);}std::error_code ec;auto sz=fs::file_size(p,ec);std::string result=w.empty()||h.empty()?"SIZE ?":w+"X"+h;if(!ec)result+=" "+std::to_string(sz/1024)+"KB";if(!d.empty()&&d!="N/A"){try{result+=" "+std::to_string(int(std::stod(d)+0.5))+"S";}catch(...){}}auto t=fs::last_write_time(p,ec);if(!ec){auto sys=std::chrono::file_clock::to_sys(t);auto tt=std::chrono::system_clock::to_time_t(sys);std::tm tm{};localtime_r(&tt,&tm);char date[16]{};std::strftime(date,sizeof(date),"%Y-%m-%d",&tm);result+=" "+std::string(date);}return result;}
// One decoder at a time; only nine small RGB565 thumbnails are kept in RAM.
class ThumbGrid {
    int fd=-1;pid_t pid=-1;size_t used=0;unsigned slot=0;std::vector<fs::path> page;
    void close_proc(){if(fd>=0){close(fd);fd=-1;}if(pid>0){kill(pid,SIGKILL);wait_media(pid);pid=-1;}used=0;}
    void next(){close_proc();while(slot<page.size()){int p[2];if(pipe2(p,O_CLOEXEC)<0){++slot;continue;}try{pid=spawn_media({"ffmpeg","-nostdin","-v","error","-threads","1","-filter_threads","1","-i",page[slot].string(),"-an","-frames:v","1","-vf","scale="+std::to_string(w)+":"+std::to_string(h)+":force_original_aspect_ratio=decrease,pad="+std::to_string(w)+":"+std::to_string(h)+":(ow-iw)/2:(oh-ih)/2","-pix_fmt","rgb565le","-threads","1","-f","rawvideo","pipe:1"},p[1],p[0]);close(p[1]);fd=p[0];fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK);return;}catch(...){close(p[0]);close(p[1]);++slot;}}}
public:
    unsigned w,h,slots;size_t start=0;std::array<std::vector<uint8_t>,9> images;std::array<bool,9> ready{};
    ThumbGrid(unsigned W,unsigned H,unsigned count=9):w(std::max(2u,W&~1u)),h(std::max(2u,H&~1u)),slots(count==6?6:9){for(auto &b:images)b.resize(size_t(w)*h*2);}
    ~ThumbGrid(){close_proc();}
    void begin(const std::vector<fs::path> &files,size_t index){size_t base=index/slots*slots;std::vector<fs::path> desired;for(size_t i=base;i<files.size()&&i<base+slots;++i)desired.push_back(files[i]);if(base==start&&desired==page)return;close_proc();start=base;page=std::move(desired);ready.fill(false);slot=0;next();}
    void tick(){if(fd<0||slot>=page.size())return;auto &b=images[slot];while(used<b.size()){auto n=read(fd,b.data()+used,b.size()-used);if(n>0){used+=size_t(n);continue;}if(n<0&&errno==EINTR)continue;if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))return;++slot;next();return;}ready[slot]=true;++slot;next();}
    void draw(Canvas &c,size_t selected){auto mint=color(111,240,205),dark=color(27,36,49);for(unsigned i=0;i<page.size();++i){unsigned x=3+(i%3)*(w+5),y=23+(i/3)*(h+5);c.rounded(x,y,w+2,h+2,4,selected==start+i?mint:dark);if(ready[i]){auto &b=images[i];for(unsigned j=0;j<h&&y+1+j<c.h;++j)for(unsigned k=0;k<w&&x+1+k<c.w;++k){auto p=(size_t(j)*w+k)*2;c.pixels[size_t(y+1+j)*c.w+x+1+k]=uint16_t(b[p]|(unsigned(b[p+1])<<8));}}else c.text(x+5,y+8,"WAIT",mint);
        auto ext=lower_text(page[i].extension().string());auto label=ext==".mp4"?(gallery_lapse(page[i])?"LAPSE":"VIDEO"):ext==".gif"?"GIF":"PHOTO";c.rounded(x+2,y+h-9,w-2,10,3,dark,220);c.text(x+4,y+h-8,label,mint);if(ext==".mp4"||ext==".gif"){unsigned px=x+w/2-3,py=y+h/2-4;for(unsigned k=0;k<7;++k)c.rect(px+k,py+k/2,1,9-k,mint);}}}
};
enum class GalleryKey { None, Back, Previous, Next, Up, Down, Play, Delete, Filter, Info, Zoom, Grid, Full, Pair };
inline constexpr unsigned gallery_footer_height=40;
inline constexpr GalleryKey gallery_key(unsigned key){switch(key){
    case KEY_ESC:case KEY_BACKSPACE:case KEY_0:case KEY_G:return GalleryKey::Back;
    case KEY_Z:case KEY_LEFT:case KEY_A:case KEY_4:return GalleryKey::Previous;
    case KEY_C:case KEY_RIGHT:case KEY_D:case KEY_6:return GalleryKey::Next;
    case KEY_F:case KEY_UP:case KEY_W:return GalleryKey::Up;
    case KEY_X:case KEY_DOWN:case KEY_S:return GalleryKey::Down;
    case KEY_5:case KEY_ENTER:return GalleryKey::Play;
    case KEY_DELETE:case KEY_K:return GalleryKey::Delete;
    case KEY_TAB:return GalleryKey::Filter;case KEY_I:return GalleryKey::Info;case KEY_M:return GalleryKey::Zoom;case KEY_T:return GalleryKey::Grid;case KEY_V:return GalleryKey::Full;case KEY_P:return GalleryKey::Pair;
    default:return GalleryKey::None;
}}
inline double gallery_duration(const fs::path &path){
    int p[2];if(pipe2(p,O_CLOEXEC)<0)return 0;pid_t child=-1;
    try{child=spawn_media({"ffprobe","-v","error","-show_entries","format=duration","-of","default=noprint_wrappers=1:nokey=1",path.string()},p[1],p[0]);}catch(...){close(p[0]);close(p[1]);return 0;}
    close(p[1]);std::string out;char b[128];for(;;){auto n=read(p[0],b,sizeof b);if(n<0&&errno==EINTR)continue;if(n<=0)break;out.append(b,size_t(n));if(out.size()>512)break;}close(p[0]);if(wait_media(child)!=0)return 0;try{double d=std::stod(out);return d>0&&d<10000000?d:0;}catch(...){return 0;}
}
inline std::string gallery_clock(double value){unsigned n=unsigned(std::max(0.0,value));auto pad=[](unsigned v){return (v<10?std::string("0"):std::string{})+std::to_string(v);};return n>=3600?std::to_string(n/3600)+":"+pad(n/60%60)+":"+pad(n%60):pad(n/60)+":"+pad(n%60);}
class Gallery {
    int fd=-1;pid_t pid=-1;size_t used=0;std::vector<uint8_t> buf;std::chrono::steady_clock::time_point due{};bool one=true,paused=false,audio_playing=false,info=false;unsigned category=0,zoom=1,base_h,volume;bool full=false;std::unique_ptr<ThumbGrid> thumbs;std::string details,selected_label,selected_filename;bool selected_has_pair=false;double duration_s=0,position_s=0;bool player_open=false;std::vector<fs::path> all;
public:
    unsigned w,h;std::vector<fs::path> files;size_t index=0;bool playing=false,valid=false,confirm=false;std::vector<uint8_t> pixels;std::string status;
    Gallery(unsigned W,unsigned H,std::vector<fs::path> list,unsigned vol=100):buf(size_t(W)*H*2),base_h(H),volume(vol),all(list),w(W),h(H),files(std::move(list)),pixels(buf.size()){}
    ~Gallery(){close_reader();}Gallery(const Gallery&)=delete;
    void close_reader(){if(fd>=0){close(fd);fd=-1;}if(pid>0){kill(pid,SIGKILL);wait_media(pid);pid=-1;}used=0;playing=false;paused=false;audio_playing=false;}
    void load(bool play=false,bool silent=false,double seek=0){close_reader();valid=false;confirm=false;status="";details.clear();selected_label=files.empty()?std::string{}:gallery_label(files[index]);selected_filename=files.empty()?std::string{}:gallery_upper(files[index].filename().string());selected_has_pair=has_pair();if(info&&!files.empty())details=media_details(files[index]);position_s=seek;duration_s=0;player_open=false;if(thumbs){thumbs->begin(files,index);return;}if(files.empty())return;player_open=lower_text(files[index].extension().string())==".mp4";if(player_open){duration_s=gallery_duration(files[index]);if(duration_s>0)position_s=std::min(position_s,std::max(0.0,duration_s-0.1));}int p[2];if(pipe2(p,O_CLOEXEC)<0)throw std::runtime_error("gallery pipe failed");one=!play;audio_playing=play&&!silent&&lower_text(files[index].extension().string())==".mp4"&&media_has_audio(files[index]);std::vector<std::string> a={"ffmpeg","-nostdin","-hide_banner","-loglevel","error","-threads","1","-protocol_whitelist","file,pipe","-filter_threads","1","-i",files[index].string(),"-an","-sn","-vf",std::string(play?"fps=10,":"")+"scale="+std::to_string(w)+":"+std::to_string(h)+":force_original_aspect_ratio=decrease,pad="+std::to_string(w)+":"+std::to_string(h)+":(ow-iw)/2:(oh-ih)/2,setsar=1"+(zoom>1?",scale="+std::to_string(w*zoom)+":"+std::to_string(h*zoom)+",crop="+std::to_string(w)+":"+std::to_string(h):""),"-pix_fmt","rgb565le"};if(position_s>0)a.insert(std::find(a.begin(),a.end(),"-i"),{"-ss",std::to_string(position_s)});if(one)a.insert(a.end(),{"-frames:v","1"});a.insert(a.end(),{"-threads","1","-f","rawvideo","pipe:1"});if(audio_playing){const char *backend=getenv("CCN_AUDIO_OUTPUT_BACKEND");if(!backend||!*backend)backend=getenv("CCN_AUDIO_BACKEND");std::string driver=backend&&std::string_view(backend)=="pulse"?"pulse":backend&&std::string_view(backend)=="null"?"null":"alsa";const char *device=getenv("CCN_AUDIO_OUTPUT");a.insert(std::find(a.begin(),a.end(),"-i"),"-re");a.insert(a.end(),{"-map","0:a:0","-vn","-ac","1","-ar","48000","-af","volume="+std::to_string(double(volume)/100),"-f",driver,driver=="null"?"/dev/null":device&&*device?device:"default"});}try{pid=spawn_media(a,p[1],p[0]);}catch(...){close(p[0]);close(p[1]);throw;}close(p[1]);fd=p[0];fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK);playing=play;status="LOADING";due=std::chrono::steady_clock::now();}
    void filter_files(){category=(category+1)%gallery_categories.size();files.clear();for(auto &p:all)if(gallery_category_matches(p,category))files.push_back(p);index=0;zoom=1;load();}
    bool has_pair()const{return !files.empty()&&std::any_of(all.begin(),all.end(),[&](const auto &p){return gallery_pair(files[index],p);});}
    void toggle_pair(){
        if(files.empty())return;
        auto current=files[index];auto it=std::find_if(all.begin(),all.end(),[&](const auto &p){return gallery_pair(current,p);});
        if(it==all.end()){status="NO MATCHING PAIR";return;}
        auto target=*it;auto pos=std::find(files.begin(),files.end(),target);
        if(pos==files.end()){category=0;files=all;pos=std::find(files.begin(),files.end(),target);}
        index=size_t(pos-files.begin());thumbs.reset();load();
    }
    void seek_by(int delta){if(!player_open||duration_s<=0)return;double target=std::clamp(position_s+delta,0.0,std::max(0.0,duration_s-0.1));bool resume=playing;load(resume,false,target);}
    bool back_to_grid(){if(thumbs)return false;full=false;h=base_h;buf.resize(size_t(w)*h*2);pixels.resize(buf.size());zoom=1;thumbs=std::make_unique<ThumbGrid>((w-17)/3,(base_h-24-(w>base_h+40?5:10))/(w>base_h+40?2:3),w>base_h+40?6:9);load();return true;}
    double position()const{return position_s;} double duration()const{return duration_s;} bool grid_open()const{return bool(thumbs);}
    void select(int d){if(files.empty())return;zoom=1;index=d<0?(index+files.size()-1)%files.size():(index+1)%files.size();load();}
    void move_row(int direction){if(!thumbs||files.empty())return;size_t target=index;if(direction<0){if(index>=3)target=index-3;}else if(index+3<files.size())target=index+3;else if(index/3+1< (files.size()+2)/3)target=files.size()-1;if(target!=index){index=target;zoom=1;load();}}
    void toggle(){if(files.empty())return;if(thumbs){thumbs.reset();load();return;}auto ext=lower_text(files[index].extension().string());if(ext==".jpg"||ext==".jpeg"||ext==".png")return;if(playing){if(audio_playing&&pid>0)kill(pid,SIGSTOP);playing=false;paused=true;status="PAUSED - 5 RESUME";}else if(paused){if(audio_playing&&pid>0)kill(pid,SIGCONT);playing=true;paused=false;status="";due=std::chrono::steady_clock::now();}else load(true,false,duration_s>0&&position_s>=duration_s?0:position_s);}
    void erase(){if(files.empty())return;if(!confirm){confirm=true;status="K AGAIN TO DELETE";return;}close_reader();std::error_code ec;if(!fs::remove(files[index],ec)){status="DELETE FAILED";confirm=false;return;}all.erase(std::remove(all.begin(),all.end(),files[index]),all.end());files.erase(files.begin()+index);if(index>=files.size())index=0;load();}
    void tick(){if(thumbs){thumbs->tick();return;}if(fd<0||paused||std::chrono::steady_clock::now()<due)return;while(used<buf.size()){auto r=read(fd,buf.data()+used,buf.size()-used);if(r>0){used+=size_t(r);continue;}if(r<0&&errno==EINTR)continue;if(r<0&&(errno==EAGAIN||errno==EWOULDBLOCK))return;bool retry=audio_playing&&!valid;bool was_one=one;close_reader();if(retry){load(true,true,position_s);status="AUDIO UNAVAILABLE";}else{if(valid&&!was_one&&player_open&&duration_s>0&&position_s>=duration_s-0.25)position_s=duration_s;status=valid?"5 REPLAY":"DECODE FAILED";}return;}pixels.swap(buf);used=0;valid=true;if(playing&&!one&&player_open)position_s=duration_s>0?std::min(duration_s,position_s+0.1):position_s+0.1;if(status=="LOADING")status="";due=std::chrono::steady_clock::now()+std::chrono::milliseconds(100);if(one){close_reader();status="READY";}}
    void action(GalleryKey key){
        if(key!=GalleryKey::Delete&&confirm){confirm=false;status="";}
        switch(key){case GalleryKey::Previous:if(player_open)seek_by(-5);else select(-1);break;case GalleryKey::Next:if(player_open)seek_by(5);else select(1);break;case GalleryKey::Up:move_row(-1);break;case GalleryKey::Down:move_row(1);break;case GalleryKey::Play:toggle();break;case GalleryKey::Delete:erase();break;case GalleryKey::Filter:filter_files();break;case GalleryKey::Pair:toggle_pair();break;case GalleryKey::Info:info=!info;if(info&&!files.empty())details=media_details(files[index]);break;case GalleryKey::Zoom:if(!files.empty()){thumbs.reset();zoom=zoom==1?2:1;load();}break;case GalleryKey::Grid:if(thumbs)thumbs.reset();else{if(full){full=false;h=base_h;buf.resize(size_t(w)*h*2);pixels.resize(buf.size());}thumbs=std::make_unique<ThumbGrid>((w-17)/3,(base_h-24-(w>base_h+40?5:10))/(w>base_h+40?2:3),w>base_h+40?6:9);}load();break;case GalleryKey::Full:{bool resume=playing;double pos=position_s;thumbs.reset();full=!full;h=full?base_h+gallery_footer_height:base_h;buf.resize(size_t(w)*h*2);pixels.resize(buf.size());load(resume,false,pos);break;}default:break;}
    }
    void draw(Canvas &c){
        auto mint=color(119,230,210),paper=color(240,244,245),dark=color(16,24,32),panel=color(30,43,54);
        c.rect(0,0,c.w,c.h,dark);
        if(c.h<gallery_footer_height||c.w<200)return;
        if(thumbs)thumbs->draw(c,index);else if(valid)for(unsigned y=0;y<h&&y+(full?0:12)<c.h;++y)for(unsigned x=0;x<w&&x<c.w;++x){auto p=(size_t(y)*w+x)*2;c.pixels[size_t(y+(full?0:12))*c.w+x]=uint16_t(pixels[p]|(unsigned(pixels[p+1])<<8));}if(full){c.rect(0,0,c.w,11,dark);c.rect(0,c.h-40,c.w,40,dark);}
        c.rounded(2,1,c.w-4,19,5,dark,230);
        c.text(7,6,files.empty()?std::string(gallery_categories[category])+" EMPTY":std::string(gallery_categories[category])+" "+std::to_string(index+1)+"/"+std::to_string(files.size()),mint);
        c.right_text(c.w-7,6,"0 BACK",mint);
        c.rect(0,c.h-40,c.w,23,dark);
        if(!files.empty()){
            if(!player_open||duration_s<=0||confirm)c.text(5,c.h-39,selected_label,mint);
            if(selected_has_pair)c.text(c.w-48,c.h-39,"P PAIR",mint);
        }
        if(info&&!files.empty()&&c.h>=90){
            const auto &name=selected_filename;
            auto chars=std::max(1u,(c.w-10)/6);size_t rows=std::min<size_t>(3,(name.size()+chars-1)/chars);
            unsigned top=c.h-42-unsigned((rows+1)*10);
            c.rect(0,top,c.w,unsigned((rows+1)*10),dark);
            for(size_t i=0;i<rows;++i){auto part=name.substr(i*chars,chars);if(i+1==rows&&name.size()>(i+1)*chars&&part.size()>3)part.replace(part.size()-3,3,"...");c.text(5,top+unsigned(i)*10,part,paper);}
            c.text(5,top+unsigned(rows)*10,details.substr(0,chars),paper);
        }
        if(player_open&&duration_s>0&&!confirm){c.text(5,c.h-39,gallery_clock(position_s)+" / "+gallery_clock(duration_s),mint);if(paused)c.text(c.w-40,c.h-39,"PAUSE",paper);else if(playing)c.text(c.w-40,c.h-39,"PLAY",paper);else if(!status.empty()&&status!="READY")c.text(c.w-65,c.h-39,status.substr(0,12),paper);c.rounded(5,c.h-27,c.w-10,4,2,panel);unsigned progress=unsigned((c.w-10)*std::clamp(position_s/duration_s,0.0,1.0));c.rounded(5,c.h-27,progress,4,2,mint);c.rounded(3+std::min(progress,c.w-10),c.h-29,6,8,3,mint);}else c.text(5,c.h-27,confirm?"K AGAIN TO DELETE":status.empty()||status=="READY"?(files.empty()?"TAB FILTER MEDIA":playing?"PLAYING":thumbs?"ARROWS MOVE ENTER OPEN TAB FILTER":"TAB FILTER T GRID I INFO M ZOOM V FULL"):status,paper);
        const char *play=thumbs?"ENT OPEN":playing?"ENT PAUSE":paused?"ENT PLAY":"ENT PLAY";
        const std::array<const char*,4> labels{player_open?"LEFT -5S":"LEFT",play,player_open?"RIGHT +5S":"RIGHT","K DELETE"};
        unsigned bw=(c.w-12)/4;
        for(unsigned i=0;i<labels.size();++i){unsigned x=3+i*(bw+2);c.rounded(x,c.h-17,bw,16,5,i==1?mint:panel);c.text(x+4,c.h-12,labels[i],i==1?dark:mint);}
    }
};
}
