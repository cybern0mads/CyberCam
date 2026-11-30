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
    unsigned w=320,h=240,count=0,filter;bool rotate;fs::path dir,raw,output;
    Creative(const fs::path &root,unsigned look,bool rot):filter(look),rotate(rot){fs::create_directories(root);auto tmp=(fs::absolute(root)/".ccn-creative-XXXXXX").string();if(!mkdtemp(tmp.data()))throw std::runtime_error("create capture spool failed");dir=tmp;raw=dir/"frames.yuv";output=fs::absolute(root)/("CCN_GIF_"+dir.filename().string().substr(14)+".gif");}
    size_t frame_bytes()const{return size_t(w)*h*3/2;}
    void add(const Yuv &f){if(count>=gif_limit)throw std::runtime_error("frame limit reached");if(fs::space(dir).available<frame_bytes()+8*1024*1024)throw std::runtime_error("not enough free storage");auto image=preview_filter(f,w,h,filter);if(rotate)rotate_owned(image);std::ofstream out(raw,std::ios::binary|std::ios::app);out.write(reinterpret_cast<const char*>(image.bytes.data()),image.bytes.size());out.close();if(!out){fs::resize_file(raw,size_t(count)*frame_bytes());throw std::runtime_error("capture spool write failed");}++count;}
    void discard(){fs::remove_all(dir);count=0;}
    fs::path finish(unsigned fps=10){if(count<2)throw std::runtime_error("need at least two frames");if(fs::space(dir).available<size_t(count)*frame_bytes()+8*1024*1024)throw std::runtime_error("not enough free storage for export; frames retained at "+dir.string());auto temp=dir/"export.gif";std::vector<std::string> a={"ffmpeg","-nostdin","-hide_banner","-loglevel","error","-y","-threads","1","-protocol_whitelist","file,pipe","-filter_threads","1","-filter_complex_threads","1","-f","rawvideo","-pixel_format","yuv420p","-color_range","pc","-video_size","320x240","-framerate",std::to_string(fps),"-i",raw.string(),"-filter_complex","[0:v]split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=bayer","-loop","0","-threads","1",temp.string()};if(wait_media(spawn_media(a))||!fs::is_regular_file(temp)||fs::file_size(temp)==0)throw std::runtime_error("GIF export failed; frames retained at "+dir.string());if(link(temp.c_str(),output.c_str())<0)throw std::runtime_error("publish GIF failed; frames retained at "+dir.string());auto result=output;discard();return result;}
};
inline bool media_file(const fs::path &p){auto e=p.extension().string();std::transform(e.begin(),e.end(),e.begin(),[](unsigned char c){return char(std::tolower(c));});return e==".jpg"||e==".jpeg"||e==".gif"||e==".mp4";}
inline std::vector<fs::path> gallery_files(const std::vector<fs::path> &roots){std::vector<fs::path> out;for(const auto &root:roots){std::error_code ec;if(!fs::is_directory(root,ec))continue;for(fs::directory_iterator it(root,fs::directory_options::skip_permission_denied,ec),end;it!=end&&!ec;it.increment(ec)){auto p=it->path();std::error_code e;if(it->is_symlink(e)||!it->is_regular_file(e)||!media_file(p))continue;out.push_back(fs::absolute(p));}}std::sort(out.begin(),out.end(),[](auto &a,auto &b){std::error_code ea,eb;auto ta=fs::last_write_time(a,ea),tb=fs::last_write_time(b,eb);return ta==tb?a.string()>b.string():ta>tb;});out.erase(std::unique(out.begin(),out.end()),out.end());return out;}
enum class GalleryKey { None, Back, Previous, Next, Play, Delete };
inline constexpr unsigned gallery_footer_height=40;
inline constexpr GalleryKey gallery_key(unsigned key){switch(key){
    case KEY_ESC:case KEY_0:case KEY_G:return GalleryKey::Back;
    case KEY_LEFT:case KEY_UP:case KEY_A:case KEY_4:return GalleryKey::Previous;
    case KEY_RIGHT:case KEY_DOWN:case KEY_D:case KEY_6:return GalleryKey::Next;
    case KEY_5:case KEY_ENTER:return GalleryKey::Play;
    case KEY_X:return GalleryKey::Delete;
    default:return GalleryKey::None;
}}
class Gallery {
    int fd=-1;pid_t pid=-1;size_t used=0;std::vector<uint8_t> buf;std::chrono::steady_clock::time_point due{};bool one=true,paused=false;
public:
    unsigned w,h;std::vector<fs::path> files;size_t index=0;bool playing=false,valid=false,confirm=false;std::vector<uint8_t> pixels;std::string status;
    Gallery(unsigned W,unsigned H,std::vector<fs::path> list):buf(size_t(W)*H*2),w(W),h(H),files(std::move(list)),pixels(buf.size()){}
    ~Gallery(){close_reader();}Gallery(const Gallery&)=delete;
    void close_reader(){if(fd>=0){close(fd);fd=-1;}if(pid>0){kill(pid,SIGKILL);wait_media(pid);pid=-1;}used=0;playing=false;paused=false;}
    void load(bool play=false){close_reader();valid=false;confirm=false;status="";if(files.empty())return;int p[2];if(pipe2(p,O_CLOEXEC)<0)throw std::runtime_error("gallery pipe failed");one=!play;std::vector<std::string> a={"ffmpeg","-nostdin","-hide_banner","-loglevel","error","-threads","1","-protocol_whitelist","file,pipe","-filter_threads","1","-i",files[index].string(),"-an","-sn","-vf",std::string(play?"fps=10,":"")+"scale="+std::to_string(w)+":"+std::to_string(h)+":force_original_aspect_ratio=decrease,pad="+std::to_string(w)+":"+std::to_string(h)+":(ow-iw)/2:(oh-ih)/2,setsar=1","-pix_fmt","rgb565le"};if(one)a.insert(a.end(),{"-frames:v","1"});a.insert(a.end(),{"-threads","1","-f","rawvideo","pipe:1"});try{pid=spawn_media(a,p[1],p[0]);}catch(...){close(p[0]);close(p[1]);throw;}close(p[1]);fd=p[0];fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK);playing=play;due=std::chrono::steady_clock::now();}
    void select(int d){if(files.empty())return;index=d<0?(index+files.size()-1)%files.size():(index+1)%files.size();load();}
    void toggle(){if(files.empty())return;auto ext=files[index].extension();if(ext==".jpg"||ext==".jpeg")return;if(playing){playing=false;paused=true;status="PAUSED - 5 RESUME";}else if(paused){playing=true;paused=false;status="";due=std::chrono::steady_clock::now();}else load(true);}
    void erase(){if(files.empty())return;if(!confirm){confirm=true;status="X AGAIN TO DELETE";return;}close_reader();std::error_code ec;if(!fs::remove(files[index],ec)){status="DELETE FAILED";confirm=false;return;}files.erase(files.begin()+index);if(index>=files.size())index=0;load();}
    void tick(){if(fd<0||paused||std::chrono::steady_clock::now()<due)return;while(used<buf.size()){auto r=read(fd,buf.data()+used,buf.size()-used);if(r>0){used+=size_t(r);continue;}if(r<0&&errno==EINTR)continue;if(r<0&&(errno==EAGAIN||errno==EWOULDBLOCK))return;close_reader();status=valid?"5 REPLAY":"DECODE FAILED";return;}pixels.swap(buf);used=0;valid=true;due=std::chrono::steady_clock::now()+std::chrono::milliseconds(100);if(one){close_reader();status="READY";}}
    void action(GalleryKey key){
        if(key!=GalleryKey::Delete&&confirm){confirm=false;status="";}
        switch(key){case GalleryKey::Previous:select(-1);break;case GalleryKey::Next:select(1);break;case GalleryKey::Play:toggle();break;case GalleryKey::Delete:erase();break;default:break;}
    }
    void draw(Canvas &c){
        auto mint=color(111,240,205),paper=color(230,241,242),dark=color(9,16,28),panel=color(27,36,49);
        c.rect(0,0,c.w,c.h,dark);
        if(c.h<gallery_footer_height||c.w<240)return;
        if(valid)for(unsigned y=0;y<h&&y<c.h-gallery_footer_height;++y)for(unsigned x=0;x<w&&x<c.w;++x){auto p=(size_t(y)*w+x)*2;c.pixels[size_t(y+12)*c.w+x]=uint16_t(pixels[p]|(unsigned(pixels[p+1])<<8));}
        c.text(5,2,files.empty()?"GALLERY EMPTY":"GALLERY "+std::to_string(index+1)+"/"+std::to_string(files.size())+" "+files[index].extension().string(),mint);
        c.text(c.w-48,2,"0 BACK",mint);
        // Status and permanent navigation occupy separate rows. Confirmation stays visible even during playback.
        c.text(5,c.h-27,confirm?"X AGAIN TO DELETE":status.empty()?(files.empty()?"NO MEDIA":playing?"PLAYING":"A/D ALSO BROWSE"):status,paper);
        const char *play=playing?"5 PAUSE":paused?"5 RESUME":"5 PLAY";
        const std::array<const char*,4> labels{"4 PREV",play,"6 NEXT","X DELETE"};
        unsigned bw=(c.w-12)/4;
        for(unsigned i=0;i<labels.size();++i){unsigned x=3+i*(bw+2);c.rect(x,c.h-17,bw,16,panel);c.text(x+4,c.h-12,labels[i],mint);}
    }
};
}
