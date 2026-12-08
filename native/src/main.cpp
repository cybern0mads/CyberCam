#include "core.hpp"
#include "recorder.hpp"
#include "video_core.hpp"
#include "presets.hpp"
#include "settings.hpp"
#include "settings_debounce.hpp"
#include "recovery.hpp"
#include "ui.hpp"
#include "creative.hpp"
#include "audio.hpp"
#include <optional>
#include <libcamera/libcamera.h>
#include <libcamera/control_ids.h>
#include <libcamera/formats.h>
#include <linux/dma-buf.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <future>
#include <iostream>
#include <mutex>
#include <thread>
#include <span>
#include <unordered_map>
#include <cstdlib>
#include <cctype>
using namespace std::chrono;
using namespace libcamera;
namespace fs=std::filesystem;
static volatile std::sig_atomic_t quit=0,exit_signal=0;
static void signal_handler(int sig){exit_signal=sig;quit=1;}
static auto now(){return steady_clock::now();}
static double ms(steady_clock::time_point t){return duration<double,std::milli>(now()-t).count();}
static void require(int result,const char *op){if(result<0)throw std::system_error(-result,std::generic_category(),op);}
struct Fd {int n=-1; Fd()=default; explicit Fd(int v):n(v){} ~Fd(){if(n>=0)close(n);} Fd(const Fd&)=delete; Fd&operator=(const Fd&)=delete;};
struct Mapping {
    void *base=MAP_FAILED;size_t size=0,delta=0,length=0;int fd=-1;
    Mapping(int f,size_t offset,size_t len,int prot):length(len),fd(f){long page=sysconf(_SC_PAGESIZE);if(page<=0||!len||offset==UINT32_MAX)throw std::runtime_error("invalid DMA plane");delta=offset%size_t(page);size=delta+len;base=mmap(nullptr,size,prot,MAP_SHARED,fd,off_t(offset-delta));if(base==MAP_FAILED)throw std::runtime_error(std::string("mmap: ")+strerror(errno));}
    ~Mapping(){if(base!=MAP_FAILED)munmap(base,size);} Mapping(const Mapping&)=delete;Mapping&operator=(const Mapping&)=delete;
    uint8_t *data()const{return static_cast<uint8_t*>(base)+delta;}
};
class Display {
    Fd fd;fb_var_screeninfo v{};fb_fix_screeninfo f{};std::unique_ptr<Mapping> mem;
public:
    explicit Display(const std::string &path):fd(open(path.c_str(),O_RDWR|O_CLOEXEC)){
        if(fd.n<0||ioctl(fd.n,FBIOGET_VSCREENINFO,&v)<0||ioctl(fd.n,FBIOGET_FSCREENINFO,&f)<0)throw std::runtime_error("cannot open framebuffer "+path);
        if(v.bits_per_pixel!=16||v.red.offset!=11||v.red.length!=5||v.green.offset!=5||v.green.length!=6||v.blue.offset!=0||v.blue.length!=5||v.red.msb_right||v.green.msb_right||v.blue.msb_right)throw std::runtime_error("framebuffer is not RGB565");
        if(v.xres<200||v.yres<120||v.xres>1920||v.yres>1080||uint64_t(v.xoffset+uint64_t(v.xres))*2>f.line_length||uint64_t(v.yoffset+uint64_t(v.yres))*f.line_length>f.smem_len)throw std::runtime_error("invalid framebuffer geometry");
        mem=std::make_unique<Mapping>(fd.n,0,f.smem_len,PROT_READ|PROT_WRITE);std::cout<<"DISPLAY "<<v.xres<<"x"<<v.yres<<" stride="<<f.line_length<<"\n";
    }
    unsigned width()const{return v.xres;}unsigned height()const{return v.yres;}
    void draw(const cc::Canvas &c){if(c.w!=v.xres||c.h!=v.yres)throw std::runtime_error("canvas mismatch");if(v.xoffset==0&&f.line_length==c.w*2)std::memcpy(mem->data()+size_t(v.yoffset)*f.line_length,c.pixels.data(),size_t(c.w)*c.h*2);else for(unsigned y=0;y<c.h;++y)std::memcpy(mem->data()+size_t(y+v.yoffset)*f.line_length+v.xoffset*2,c.pixels.data()+size_t(y)*c.w,c.w*2);}
};
static bool bit(const unsigned long *bits,unsigned n){return (bits[n/(8*sizeof(unsigned long))]>>(n%(8*sizeof(unsigned long))))&1;}
static int keyboard(const std::string &path){
    if(!path.empty())return open(path.c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
    if(!fs::exists("/dev/input"))return -1;
    std::vector<std::pair<int,std::string>> candidates;
    for(const auto &entry:fs::directory_iterator("/dev/input")){auto p=entry.path().string();if(!entry.path().filename().string().starts_with("event"))continue;Fd fd(open(p.c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC));if(fd.n<0)continue;unsigned long keys[(KEY_MAX+8*sizeof(unsigned long))/(8*sizeof(unsigned long))]{};if(ioctl(fd.n,EVIOCGBIT(EV_KEY,sizeof(keys)),keys)<0||!bit(keys,KEY_ESC)||!bit(keys,KEY_ENTER))continue;char name[256]{};ioctl(fd.n,EVIOCGNAME(sizeof(name)-1),name);std::string lower=name;for(char &c:lower)c=char(std::tolower(static_cast<unsigned char>(c)));candidates.emplace_back(lower.find("tca8418")!=std::string::npos?0:1,p);}
    if(candidates.empty())return -1;
    std::sort(candidates.begin(),candidates.end());std::cout<<"KEYBOARD "<<candidates.front().second<<"\n";return open(candidates.front().second.c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
}
struct Opt {unsigned w=320,h=240,fps=15,seconds=0,shots=0,record_seconds=0,lapse_seconds=0,interval_ms=1000,playback_fps=15,camera_buffers=0,filter=0;bool headless=false,rotate=true,full_sensor=true,explicit_size=false,explicit_fps=false,explicit_interval=false,explicit_playback=false,dynamic=false,explicit_filter=false;std::string fb="/dev/fb0",key,output,settings;};
static Opt options(int argc,char **argv){Opt o;const char *home=getenv("HOME");o.output=std::string(home?home:".")+"/Pictures/CyberCamNative";for(int i=1;i<argc;++i){std::string a=argv[i];auto arg=[&](){if(++i>=argc)throw std::runtime_error("missing value for "+a);return std::string(argv[i]);};auto num=[&](){auto s=arg();size_t pos=0;auto n=std::stoul(s,&pos);if(pos!=s.size()||n>3600000)throw std::runtime_error("invalid numeric argument");return unsigned(n);};if(a=="--headless")o.headless=true;else if(a=="--seconds")o.seconds=num();else if(a=="--shots")o.shots=num();else if(a=="--record-seconds")o.record_seconds=num();else if(a=="--lapse-seconds")o.lapse_seconds=num();else if(a=="--interval-ms"){o.interval_ms=num();o.explicit_interval=true;}else if(a=="--playback-fps"){o.playback_fps=num();o.explicit_playback=true;}else if(a=="--filter"){auto f=arg();if(!cc::selectable_filter_name(f))throw std::runtime_error("invalid filter");o.filter=cc::filter_id(f);o.explicit_filter=true;}else if(a=="--fps"){o.fps=num();o.explicit_fps=true;}else if(a=="--camera-buffers"){o.camera_buffers=num();if(o.camera_buffers<1||o.camera_buffers>3)throw std::runtime_error("camera buffers must be 1, 2 or 3");}else if(a=="--rotation"){auto n=num();if(n!=0&&n!=180)throw std::runtime_error("rotation must be 0 or 180");o.rotate=n==180;}else if(a=="--size"){o.explicit_size=true;auto s=arg();auto p=cc::find_preset(s);if(!p)throw std::runtime_error("invalid size");o.w=p->w;o.h=p->h;}else if(a=="--auto-sensor")o.full_sensor=false;else if(a=="--fb")o.fb=arg();else if(a=="--keyboard")o.key=arg();else if(a=="--output")o.output=arg();else if(a=="--settings")o.settings=arg();else if(a=="--help"){std::cout<<"CyberCam Native 0.8.2 ghost7 native camera\n--test-sound (photo and video cues; no camera)\n--filter NAME --headless --seconds N --shots N --size 320x240|640x480|960x720|1280x720|1280x960|1440x1080|1640x1232|1920x1080|2304x1728|3280x2464 --fps 1..30 --camera-buffers 1|2|3 (1: fixed 8 MP photo diagnostic only) --rotation 0|180 --auto-sensor --fb PATH --keyboard PATH --output DIR\n--record-seconds N automatic recording after one second; 1/3 mode, 6 capture or video start/stop, Q/Esc exit. Video and lapse: 640x480 through 1920x1080 presets; 1640x1232 experimental.\n--lapse-seconds N --interval-ms N --playback-fps N; key 4 timelapse (2 legacy fixed-size only), 6 start/stop.\nWithout --size or automatic tests: independent mode presets; 2 GIF, G gallery (Fn arrows or F/Z/X/C move, Enter open/play, video left/right seek, P pair, Tab category, I info, K twice delete, 0 back); E export, X cancel; 7 size, 8 interval, R playback FPS, 5 look, L looks menu, N normal, 9 settings, 0 mode menu, --settings PATH.\n";std::exit(0);}else throw std::runtime_error("unknown option "+a);}if(o.fps<1||o.fps>30||o.shots>30)throw std::runtime_error("fps 1..30 and shots 0..30 required");if(o.record_seconds&&o.lapse_seconds)throw std::runtime_error("choose video or timelapse");if(o.interval_ms<100||o.interval_ms>3600000||o.playback_fps<1||o.playback_fps>30||o.lapse_seconds>3600||o.record_seconds>3600||o.seconds>7200)throw std::runtime_error("invalid timing settings");if(o.lapse_seconds){if(o.lapse_seconds*1000<o.interval_ms)throw std::runtime_error("timelapse duration shorter than interval");o.record_seconds=o.lapse_seconds;}if(o.record_seconds&&!cc::can_record(o.w,o.h))throw std::runtime_error("selected size is photo-only");if(o.record_seconds&&!o.seconds)o.seconds=o.record_seconds+5;if(o.record_seconds&&o.seconds<o.record_seconds+3)throw std::runtime_error("--seconds must be at least record-seconds + 3");if(o.record_seconds&&o.shots)throw std::runtime_error("test recording and automatic photos separately");o.dynamic=!o.headless&&!o.explicit_size&&!o.record_seconds&&!o.shots;if(o.camera_buffers==1&&(!o.explicit_size||o.w!=3280||o.h!=2464||o.record_seconds))throw std::runtime_error("one camera buffer requires fixed 3280x2464 photo mode");if(!o.explicit_fps&&cc::needs_lowmem(*cc::find_preset(o.w,o.h)))o.fps=10;if(o.dynamic&&((o.explicit_interval&&!cc::contains(cc::intervals,o.interval_ms))||(o.explicit_playback&&!cc::contains(cc::playback_rates,o.playback_fps))))throw std::runtime_error("interactive interval/playback must match a settings preset; use --size for diagnostic values");return o;}
class CameraEngine {
    CameraManager manager;std::shared_ptr<Camera> cam;std::unique_ptr<CameraConfiguration> cfg;std::unique_ptr<FrameBufferAllocator> alloc;
    std::vector<std::unique_ptr<Request>> requests;std::unordered_map<FrameBuffer*,std::vector<std::unique_ptr<Mapping>>> maps;
    std::mutex mutex;std::vector<Request*> completed;bool accepting=false,started=false,acquired=false,connected=false,manager_started=false;
    Stream *stream=nullptr;
    void complete(Request *req){std::lock_guard<std::mutex> lock(mutex);if(accepting&&req->status()==Request::RequestComplete)completed.push_back(req);}
public:
    unsigned w=0,h=0,stride=0;
    CameraEngine()=default;~CameraEngine(){shutdown();}
    void start(const Opt &o){auto t=now();require(manager.start(),"CameraManager.start");manager_started=true;std::cout<<"CAMERA_MANAGER_MS "<<ms(t)<<"\n";if(manager.cameras().empty())throw std::runtime_error("no camera detected");cam=manager.cameras()[0];require(cam->acquire(),"camera.acquire");acquired=true;
        const std::array roles{StreamRole::Viewfinder};cfg=cam->generateConfiguration(roles);if(!cfg||cfg->empty())throw std::runtime_error("no viewfinder configuration");auto &s=cfg->at(0);s.size={o.w,o.h};s.pixelFormat=formats::YUV420;s.colorSpace=ColorSpace::Sycc;const auto *preset=cc::find_preset(o.w,o.h);if(!preset)throw std::runtime_error("unknown camera preset");s.bufferCount=o.camera_buffers?o.camera_buffers:(preset->sensor_w==3280?2:3);
        if(o.full_sensor){cfg->sensorConfig=SensorConfiguration{};cfg->sensorConfig->outputSize=Size{preset->sensor_w,preset->sensor_h};cfg->sensorConfig->bitDepth=10;}
        if(cfg->validate()==CameraConfiguration::Invalid)throw std::runtime_error("invalid camera configuration; try --auto-sensor");
        if(s.size.width!=o.w||s.size.height!=o.h)throw std::runtime_error("camera adjusted requested resolution to "+s.size.toString());
        if(s.pixelFormat!=formats::YUV420||s.size.width%2||s.size.height%2||s.stride%2)throw std::runtime_error("unsupported adjusted format");
        if(!s.colorSpace||*s.colorSpace!=ColorSpace::Sycc)throw std::runtime_error("expected sYCC full-range camera color space");
        require(cam->configure(cfg.get()),"camera.configure");w=s.size.width;h=s.size.height;stride=s.stride;stream=s.stream();std::cout<<"STREAM "<<s.toString()<<" stride="<<stride<<" buffers="<<s.bufferCount<<"\n";
        alloc=std::make_unique<FrameBufferAllocator>(cam);require(alloc->allocate(stream),"buffer allocation");auto &buffers=alloc->buffers(stream);if(buffers.empty())throw std::runtime_error("no allocated buffers");completed.reserve(buffers.size());
        for(auto &buf:buffers){auto &mapped=maps[buf.get()];for(auto &p:buf->planes())mapped.push_back(std::make_unique<Mapping>(p.fd.get(),p.offset,p.length,PROT_READ));auto req=cam->createRequest();if(!req)throw std::runtime_error("createRequest failed");require(req->addBuffer(stream,buf.get()),"addBuffer");requests.push_back(std::move(req));}
        cam->requestCompleted.connect(this,&CameraEngine::complete);connected=true;ControlList startup_controls(cam->controls());if(cam->controls().find(controls::FrameDurationLimits.id())!=cam->controls().end()){int64_t d=1000000/o.fps;std::array<int64_t,2> limits{d,d};startup_controls.set(controls::FrameDurationLimits,
#if defined(CC_LIBCAMERA_LEGACY_SPAN)
libcamera::Span<const int64_t,2>(limits)
#else
std::span<const int64_t,2>(limits)
#endif
);}
        {std::lock_guard<std::mutex> lock(mutex);accepting=true;}require(cam->start(&startup_controls),"camera.start");started=true;for(auto &req:requests)require(cam->queueRequest(req.get()),"queueRequest");std::cout<<"CAMERA_START_MS "<<ms(t)<<"\n";
    }
    void drain(std::vector<Request*> &out){std::lock_guard<std::mutex> lock(mutex);out.swap(completed);}
    bool ev_supported()const{return cam&&cam->controls().find(controls::ExposureValue.id())!=cam->controls().end();}
    bool wb_supported()const{return cam&&cam->controls().find(controls::AwbMode.id())!=cam->controls().end();}
    void recycle(Request *r,unsigned ev=2,unsigned wb=0){r->reuse(Request::ReuseBuffers);if(ev_supported())r->controls().set(controls::ExposureValue,float(int(ev)-2));if(wb_supported()){const std::array<int32_t,4> modes{
#if defined(CC_LIBCAMERA_LEGACY_AWB)
controls::AwbAuto,controls::AwbDaylight,controls::AwbCloudy,controls::AwbTungsten
#else
controls::AwbModeAuto,controls::AwbModeDaylight,controls::AwbModeCloudy,controls::AwbModeTungsten
#endif
};r->controls().set(controls::AwbMode,modes.at(wb));}require(cam->queueRequest(r),"requeue");}
    template<class Fn>void read(Request *r,Fn fn){auto *buf=r->findBuffer(stream);if(!buf)throw std::runtime_error("request has no buffer");auto &p=maps.at(buf);std::array<int,3> synced{};size_t ns=0;auto end=[&](){for(size_t i=0;i<ns;++i){int fd=synced[i];dma_buf_sync s{DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ};while(ioctl(fd,DMA_BUF_IOCTL_SYNC,&s)<0&&errno==EINTR){}}};try{for(auto &m:p){if(std::find(synced.begin(),synced.begin()+ns,m->fd)!=synced.begin()+ns)continue;if(ns>=synced.size())throw std::runtime_error("too many DMA planes");dma_buf_sync s{DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ};int rc;do{rc=ioctl(m->fd,DMA_BUF_IOCTL_SYNC,&s);}while(rc<0&&(errno==EINTR||errno==EAGAIN));if(rc<0)throw std::runtime_error(std::string("DMA sync: ")+strerror(errno));synced[ns++]=m->fd;}cc::Yuv f{};f.w=w;f.h=h;
        if(p.size()==3){f.y={p[0]->data(),p[0]->length,stride};f.u={p[1]->data(),p[1]->length,stride/2};f.v={p[2]->data(),p[2]->length,stride/2};}else if(p.size()==1){size_t n=size_t(stride)*h;if(p[0]->length<n+n/2)throw std::runtime_error("short contiguous YUV buffer");auto d=p[0]->data();f.y={d,n,stride};f.u={d+n,n/4,stride/2};f.v={d+n+n/4,n/4,stride/2};}else throw std::runtime_error("unsupported YUV plane count");cc::check(f);fn(f);end();}catch(...){end();throw;}}
    void shutdown()noexcept{{std::lock_guard<std::mutex> lock(mutex);accepting=false;}if(started){cam->stop();started=false;}if(connected){cam->requestCompleted.disconnect(this,&CameraEngine::complete);connected=false;}completed.clear();requests.clear();maps.clear();alloc.reset();cfg.reset();if(acquired){cam->release();acquired=false;}cam.reset();if(manager_started){manager.stop();manager_started=false;}}
};

// Recreate the manager when the pipeline profile changes. The environment is
// process-local and only changed after the previous manager has been destroyed.
static void log_cma(const char *stage){std::ifstream in("/proc/meminfo");std::string line;while(std::getline(in,line)){if(line.starts_with("CmaFree:")){std::cout<<"CMA "<<stage<<" "<<line<<"\n";break;}}}
struct CameraSession {
    std::unique_ptr<CameraEngine> camera;
    Opt current;
    std::optional<std::string> original;
    fs::path lowmem;
    CameraSession(){if(const char *v=getenv("LIBCAMERA_RPI_CONFIG_FILE"))original=v;lowmem=fs::read_symlink("/proc/self/exe").parent_path().parent_path()/"config/low-memory.yaml";}
    ~CameraSession(){camera.reset();restore();}
    void restore()noexcept{if(original)setenv("LIBCAMERA_RPI_CONFIG_FILE",original->c_str(),1);else unsetenv("LIBCAMERA_RPI_CONFIG_FILE");}
    void open(const Opt &o,bool retry=false){
        camera.reset();log_cma("AFTER_RELEASE");restore();Opt applied=o;
        auto *p=cc::find_preset(o.w,o.h);if(!p)throw std::runtime_error("unknown profile");
        bool low=retry||cc::needs_lowmem(*p);
        if(low&&(!original||o.dynamic||retry)){if(!fs::is_regular_file(lowmem))throw std::runtime_error("missing bundled low-memory profile");if(setenv("LIBCAMERA_RPI_CONFIG_FILE",lowmem.c_str(),1)<0)throw std::runtime_error("set camera profile failed");}
        // Full-resolution stills passed hardware QA at one buffer (8.33 FPS).
        // Preserve explicit two-buffer diagnostics and all smaller/recording profiles.
        if(low)applied.camera_buffers=(o.camera_buffers==1 || (o.camera_buffers==0 && o.w==3280 && o.h==2464))?1:2;
        std::cout<<"CAMERA_PROFILE "<<o.w<<"x"<<o.h<<" fps="<<o.fps<<" "<<(low&&(!original||o.dynamic||retry)?"low-memory":original?"external":"standard")<<"\n";
        try{auto next=std::make_unique<CameraEngine>();next->start(applied);camera=std::move(next);current=o;log_cma("ACTIVE");}
        catch(const std::exception &e){if(!retry&&o.dynamic&&!original&&!low&&cc::memory_failure(e)){std::cerr<<"CAMERA_RETRY_LOW_MEMORY "<<e.what()<<"\n";open(o,true);return;}throw;}
    }
    bool same(const Opt &o)const{return camera&&current.w==o.w&&current.h==o.h&&current.fps==o.fps;}
};
static Opt mode_options(Opt o,const cc::Settings &s,cc::Mode mode){auto p=cc::find_preset(s.size(mode));if(!p)throw std::runtime_error("invalid mode preset");o.w=p->w;o.h=p->h;if(!o.explicit_fps)o.fps=cc::profile_fps(mode,*p);o.interval_ms=s.interval;o.playback_fps=s.playback;return o;}
static Opt open_preferred(CameraSession &session,const Opt &base,const cc::Settings &preferred,cc::Mode mode){
    Opt active;
    auto actual=cc::recover_resolution(mode,preferred.size(mode),[&](std::string_view size){
        if(quit)throw std::runtime_error("camera opening cancelled");
        auto attempt=preferred;attempt.size(mode)=size;
        auto next=mode_options(base,attempt,mode);session.open(next);active=next;
    },[&](std::string_view size,unsigned attempt,const std::exception &e){
        std::cerr<<"CAMERA_PROFILE_FAILED "<<size<<" attempt="<<attempt<<" "<<e.what()<<"\n";
        session.camera.reset();session.restore();
    });
    if(actual!=preferred.size(mode))std::cerr<<"RESOLUTION_FALLBACK preferred="<<preferred.size(mode)<<" active="<<actual<<"\n";
    return active;
}
static std::string active_size(const Opt &o){return std::to_string(o.w)+"x"+std::to_string(o.h);}
static fs::path settings_path(const Opt &o){if(!o.settings.empty())return o.settings;const char *xdg=getenv("XDG_CONFIG_HOME");const char *home=getenv("HOME");return (xdg&&*xdg?fs::path(xdg):fs::path(home?home:".")/".config")/"cybercam-native/settings.conf";}
static void draw_ui(cc::Canvas &c,const cc::Yuv &f,bool rotate,cc::Mode mode,bool saving,double fps,cc::Recorder::State rec,unsigned interval,unsigned playback,bool dynamic,const std::string &notice,unsigned elapsed,unsigned samples,unsigned filter,bool gif_active,bool gif_export,unsigned gif_count,unsigned strength,bool grid,cc::Recorder::Audio audio,unsigned zoom,unsigned level){
    auto mint=cc::color(92,238,201),paper=cc::aurora_text,magenta=cc::aurora_red;unsigned panel=std::min(99u,c.w/3),vw=c.w-panel;
    bool video=mode==cc::Mode::Video||mode==cc::Mode::Lapse,lapse=mode==cc::Mode::Lapse,active=rec==cc::Recorder::State::Starting||rec==cc::Recorder::State::Recording;
    bool immersive=video&&(active||rec==cc::Recorder::State::Stopping);if(immersive)vw=c.w;
    auto source=cc::zoom_view(f,zoom);if(filter){auto r=cc::fit(f.w,f.h,{0,0,vw,c.h});auto preview=cc::preview_filter(source,r.w,r.h,filter,strength);c.view(preview.view(),{0,0,vw,c.h},rotate);}else c.view(source,{0,0,vw,c.h},rotate);if(grid){auto r=cc::fit(f.w,f.h,{0,0,vw,c.h});for(unsigned i=1;i<3;++i){c.rect(r.x+r.w*i/3,r.y,1,r.h,cc::color(130,130,130));c.rect(r.x,r.y+r.h*i/3,r.w,1,cc::color(130,130,130));}}if(immersive){cc::recording_overlay(c,mode,rec==cc::Recorder::State::Starting,rec==cc::Recorder::State::Stopping,elapsed,samples,f.w,f.h,interval,playback,unsigned(fps+0.5),notice,audio==cc::Recorder::Audio::Active,level);return;}
    c.rect(vw,0,panel,c.h,cc::aurora_bg);c.text(vw+7,5,"CYBERCAM",mint);cc::main_menu(c,vw+5,panel-10,mode,dynamic);
    c.text(vw+7,119,gif_export?"EXPORTING":gif_active?"F:"+std::to_string(gif_count):rec==cc::Recorder::State::Starting?"PREPARING":rec==cc::Recorder::State::Recording?"RECORDING":rec==cc::Recorder::State::Stopping?"FINALIZING":rec==cc::Recorder::State::Failed?"VIDEO ERROR":mode==cc::Mode::Video&&audio==cc::Recorder::Audio::Unavailable?"MIC FAILED":"READY",paper);
    c.rounded(vw+5,132,panel-10,19,5,active||gif_active?magenta:mint);c.text(vw+9,138,mode==cc::Mode::Gif?(gif_export?"WAIT":gif_active?"6 STOP":"6 CAPTURE"):video?(active?"6 STOP":rec==cc::Recorder::State::Stopping?"WAIT":"6 START"):cc::photo_action(saving),cc::color(9,24,28));c.text(vw+7,158,std::to_string(unsigned(fps+0.5))+"FPS Q EXIT",paper);
    cc::aurora_pill(c,2,1,vw-4,16);c.text(6,5,std::string(cc::filter_names.at(filter))+" / "+std::to_string(f.w)+"X"+std::to_string(f.h),mint);
    if(lapse){cc::aurora_pill(c,2,c.h-45,vw-4,27);c.text(6,c.h-42,"8 INT "+cc::interval_seconds(interval)+" R "+std::to_string(playback)+"FPS",mint);c.text(6,c.h-30,"7 SIZE  L LOOKS  N NORMAL",paper);}
    cc::aurora_pill(c,2,c.h-17,vw-4,15);c.text(6,c.h-13,notice.empty()?(mode==cc::Mode::Gif?(gif_active?"E EXPORT X CANCEL":"5 NEXT  L LOOKS  N NORMAL"):lapse?"5 NEXT  6 START/STOP":video?"5 NEXT  7 SIZE  L LOOKS  N NORMAL":"5 NEXT  7 SIZE  L LOOKS  N NORMAL"):notice,paper);
}
static bool brightness(unsigned percent){std::ifstream in("/sys/class/backlight/backlight/max_brightness");unsigned maximum=0;if(!(in>>maximum)||!maximum)return false;std::ofstream out("/sys/class/backlight/backlight/brightness");if(!out)return false;out<<std::max(1u,unsigned(uint64_t(maximum)*percent/100))<<"\n";out.close();return bool(out);}
int main(int argc,char **argv){
    std::cout.setf(std::ios::unitbuf);signal(SIGINT,signal_handler);signal(SIGTERM,signal_handler);
    try{
        if(argc==2&&std::string_view(argv[1])=="--test-sound"){bool ok=true;for(auto kind:{cc::Cue::Photo,cc::Cue::VideoStart,cc::Cue::VideoStop}){ok=cc::try_play_cue(kind,0,70)&&ok;std::this_thread::sleep_for(milliseconds(150));}return ok?0:1;}
        auto o=options(argc,argv);auto launch=now();std::cout<<"CyberCam Native 0.8.2 ghost7 RELEASE CANDIDATE\n";
        std::unique_ptr<Display> display;if(!o.headless)display=std::make_unique<Display>(o.fb);
        Fd key(o.headless?-1:keyboard(o.key));if(!o.headless&&key.n<0)std::cerr<<"No keyboard; use Ctrl-C or --seconds\n";
        cc::Canvas canvas(display?display->width():320,display?display->height():170);
        cc::Mode mode=o.lapse_seconds?cc::Mode::Lapse:o.record_seconds?cc::Mode::Video:cc::Mode::Photo;
        auto path=settings_path(o);cc::Settings settings;unsigned menu=0,selected=0,look_selected=0,mode_selected=0;
        if(o.dynamic){settings=cc::load_settings(path);if(o.explicit_interval)settings.interval=o.interval_ms;if(o.explicit_playback)settings.playback=o.playback_fps;}
        cc::SettingsDebounce settings_debounce;
        auto save=[&](){if(o.dynamic)settings_debounce.mark(now());};
        auto flush_settings=[&](){if(!o.dynamic)return;try{if(cc::save_settings(path,settings))std::cout<<"SETTINGS_SAVED "<<path<<"\n";settings_debounce.saved();}catch(const std::exception &e){settings_debounce.failed(now());std::cerr<<"SETTINGS_ERROR "<<e.what()<<"\n";}};
        if(o.explicit_filter)settings.filter=o.filter;
        if(o.dynamic&&getenv("CCN_MANAGE_BRIGHTNESS")&&!brightness(settings.brightness))std::cerr<<"BRIGHTNESS_ACCESS_DENIED\n";
        CameraSession session;Opt active=o.dynamic?mode_options(o,settings,mode):o;
        if(o.dynamic)active=open_preferred(session,o,settings,mode);else session.open(active);
        std::vector<Request*> batch;batch.reserve(16);bool snap=false;unsigned pending_shots=0;auto shutter_due=now();cc::LapseClock lapse_clock;unsigned lapse_samples=0;
        cc::Recorder recorder;bool auto_started=false,auto_stopped=false,record_ready=false;auto record_start=now();
        std::future<void> cue_task;bool pending_record=false,record_sound_pending=false,start_cue_issued=false;cc::Mode sound_mode=mode;
        auto recording_active=[&](){if(pending_record)return true;auto st=recorder.state();return st==cc::Recorder::State::Starting||st==cc::Recorder::State::Recording||st==cc::Recorder::State::Stopping;};
        auto begin_video=[&](){auto &camera=*session.camera;if(!cc::can_record(camera.w,camera.h)){std::cerr<<"VIDEO_ERROR selected size is photo-only\n";return;}if(cc::find_preset(camera.w,camera.h)->experimental)std::cout<<"EXPERIMENTAL_ENCODER_SIZE "<<camera.w<<"x"<<camera.h<<"\n";fs::create_directories(o.output);bool lapse=mode==cc::Mode::Lapse;auto name=fs::path(o.output)/(std::string(lapse?"CCN_LAPSE_":"CCN_VIDEO_")+std::to_string(duration_cast<microseconds>(system_clock::now().time_since_epoch()).count())+".mp4");record_start=now();record_ready=false;lapse_clock.reset();lapse_samples=0;recorder.start(camera.w,camera.h,lapse?active.playback_fps:active.fps,o.rotate,name,lapse,settings.filter,settings.bitrate,settings.strength,settings.microphone,settings.audio_profile,settings.audio_gain,settings.audio_limiter);std::cout<<"RECORD_LOOK "<<cc::filter_names.at(settings.filter)<<"\n";std::cout<<(lapse?"TIMELAPSE_REQUEST interval_ms="+std::to_string(active.interval_ms)+" playback_fps="+std::to_string(active.playback_fps):"RECORD_REQUEST")<<"\n";};
        unsigned shots=0;std::future<void> writer;std::unique_ptr<cc::Creative> creative;std::unique_ptr<cc::Gallery> gallery;bool creative_snap=false,creative_export=false;auto creative_due=now();auto last=now(),period=last,first=last,lastshot=last,switch_start=last;bool got=false,switch_pending=false;size_t frames=0,drawn=0,dropped=0,total=0;double fps=0;int result=0;std::string notice;auto notice_until=now();
        auto notify=[&](std::string msg){notice=std::move(msg);notice_until=now()+seconds(3);};
        auto cue_busy=[&](){if(!cue_task.valid())return false;if(cue_task.wait_for(seconds(0))!=std::future_status::ready)return true;cue_task.get();return false;};
        auto cue=[&](cc::Cue kind){if(!o.dynamic||!settings.shutter||settings.sound_style>=3||!settings.sound_volume||cue_busy()){if(kind!=cc::Cue::LapseFrame)std::cout<<"CAMERA_SOUND_SKIPPED cue="<<unsigned(kind)<<" enabled="<<settings.shutter<<" style="<<settings.sound_style<<" volume="<<settings.sound_volume<<" busy="<<cue_busy()<<"\n";return false;}try{cue_task=std::async(std::launch::async,cc::play_cue,kind,settings.sound_style,settings.sound_volume);return true;}catch(...){return false;}};
        auto request_record=[&](){sound_mode=mode;record_sound_pending=true;pending_record=true;start_cue_issued=false;notify("STARTING");};
        auto change=[&](cc::Mode target,const cc::Settings &candidate){
            if(recording_active()||writer.valid()||snap||pending_shots||creative){std::cout<<"CAMERA_BUSY\n";notify("WAIT FOR CAPTURE");return;}
            if(!o.dynamic){mode=target;std::cout<<"MODE "<<(mode==cc::Mode::Photo?"PHOTO":mode==cc::Mode::Video?"VIDEO":"TIMELAPSE")<<" no camera restart (fixed size)\n";return;}
            auto next=mode_options(o,candidate,target);
            if(session.same(next)){mode=target;settings=candidate;active=next;save();std::cout<<"MODE_SWITCH_NO_RESTART "<<active.w<<"x"<<active.h<<"\n";return;}
            // Never retain requests from a previous session. No writer or encoder is active here.
            recorder.join();batch.clear();switch_start=now();
            if(display){canvas.rect(2,canvas.h-17,canvas.w-102,15,cc::color(17,32,43));canvas.text(6,canvas.h-13,"CHANGING CAMERA",cc::color(92,238,201));display->draw(canvas);}
            auto previous=active;std::cout<<"CAMERA_SWITCH "<<previous.w<<"x"<<previous.h<<" -> "<<next.w<<"x"<<next.h<<"\n";
            try{active=open_preferred(session,o,candidate,target);mode=target;settings=candidate;save();notify(active_size(active)==settings.size(mode)?"RESOLUTION READY":"LOW MEMORY FALLBACK");}
            catch(const std::exception &e){std::cerr<<"CAMERA_SWITCH_FAILED "<<e.what()<<"; restoring previous profile\n";auto recovery=settings;recovery.size(mode)=active_size(previous);active=open_preferred(session,o,recovery,mode);notify("SIZE FAILED - RESTORED");}
            last=period=now();frames=drawn=dropped=0;fps=0;switch_pending=true;
        };
        auto export_creative=[&](){if(!creative||creative->count<2){notify("NEED 2 FRAMES");return;}auto capture=std::move(creative);creative_snap=false;creative_export=true;notify("EXPORTING");writer=std::async(std::launch::async,[capture=std::move(capture)](){auto t=now();auto out=capture->finish();std::cout<<"CREATIVE_SAVED_MS "<<ms(t)<<" "<<out.string()<<"\n";});};
        auto enter_gallery=[&](){if(recording_active()||writer.valid()||snap||pending_shots||creative){notify("FINISH CAPTURE FIRST");return;}if(!display)return;recorder.join();batch.clear();session.camera.reset();try{std::vector<fs::path> roots{fs::path(o.output)};if(const char *home=getenv("HOME"))roots.push_back(fs::path(home)/"Pictures/CyberCam");gallery=std::make_unique<cc::Gallery>(canvas.w,canvas.h-cc::gallery_footer_height,cc::gallery_files(roots),settings.playback_volume);gallery->back_to_grid();menu=3;}catch(const std::exception &e){std::cerr<<"GALLERY_ERROR "<<e.what()<<"\n";gallery.reset();active=open_preferred(session,o,settings,mode);last=period=now();notify("GALLERY FAILED");}};
        auto leave_gallery=[&](){gallery.reset();menu=0;active=open_preferred(session,o,settings,mode);last=period=now();frames=drawn=dropped=0;notify("CAMERA READY");};
        auto previous_loop=now();bool camera_recovered=false;
        while(!quit){
            if(pending_record&&!cue_busy()){if(!start_cue_issued){start_cue_issued=true;cue(mode==cc::Mode::Lapse?cc::Cue::LapseStart:cc::Cue::VideoStart);}else{pending_record=false;begin_video();notice.clear();}}
            if(record_sound_pending&&!recording_active()&&!cue_busy()){record_sound_pending=false;cue(recorder.state()==cc::Recorder::State::Failed?cc::Cue::Error:sound_mode==cc::Mode::Lapse?cc::Cue::LapseStop:cc::Cue::VideoStop);}
            auto loop_now=now();if(loop_now-previous_loop>seconds(5)){std::cerr<<"APP_LOOP_GAP_MS "<<duration_cast<milliseconds>(loop_now-previous_loop).count()<<" recording="<<recording_active()<<"\n";last=loop_now;}previous_loop=loop_now;
            if(!recording_active()&&!writer.valid()&&!creative&&!pending_shots&&!snap&&settings_debounce.due(now()))flush_settings();
            if(got&&o.seconds&&now()-first>=seconds(o.seconds))break;
            if(writer.valid()&&writer.wait_for(seconds(0))==std::future_status::ready){try{writer.get();if(creative_export)cue(cc::Cue::GifDone);notify(creative_export?"ANIMATION SAVED":"JPEG SAVED");creative_export=false;}catch(const std::exception &e){std::cerr<<"CAPTURE_ERROR "<<e.what()<<"\n";cue(cc::Cue::Error);notify(creative_export?"EXPORT FAILED - FRAMES KEPT":"JPEG SAVE FAILED");creative_export=false;pending_shots=0;snap=false;if(!o.dynamic)throw;}}
            if(key.n>=0){input_event e{};while(::read(key.n,&e,sizeof(e))==sizeof(e)){
                if(e.type!=EV_KEY)continue;
                // Only repeat navigation, never change a value or trigger capture on autorepeat.
                auto nav=cc::settings_key(e.code);auto arrow=cc::menu_arrow(e.code);bool direction=arrow==KEY_LEFT||arrow==KEY_RIGHT||arrow==KEY_UP||arrow==KEY_DOWN;
                if(e.value!=1&&!(e.value==2&&((gallery&&gallery->grid_open()&&direction)||(menu==1&&direction)||((menu==2||menu==4)&&(nav==cc::SettingsKey::Up||nav==cc::SettingsKey::Down)))))continue;
                if(menu||gallery)std::cout<<"MENU_KEY raw="<<e.code<<" mapped="<<arrow<<" value="<<e.value<<" menu="<<menu<<"\n";
                if(pending_record){if(e.code==KEY_6||e.code==KEY_X){pending_record=false;record_sound_pending=false;notify("START CANCELLED");}continue;}
                if(e.code==KEY_Q||(e.code==KEY_ESC&&!menu)){if(recording_active()){notify("6 STOP RECORDING FIRST");std::cerr<<"EXIT_BLOCKED_RECORDING\n";continue;}quit=1;break;}
                if(gallery){try{auto action=cc::gallery_key(e.code);if(action==cc::GalleryKey::Back){if(!gallery->back_to_grid())leave_gallery();}else{gallery->action(action);if(action==cc::GalleryKey::Previous||action==cc::GalleryKey::Next||action==cc::GalleryKey::Up||action==cc::GalleryKey::Down||action==cc::GalleryKey::Pair)std::cout<<"GALLERY_SELECTED "<<(gallery->files.empty()?0:gallery->index+1)<<"/"<<gallery->files.size()<<" key="<<e.code<<" file="<<(gallery->files.empty()?std::string{}:gallery->files[gallery->index].filename().string())<<"\n";}}catch(const std::exception &ex){std::cerr<<"GALLERY_ERROR "<<ex.what()<<"\n";if(gallery)gallery->status="GALLERY ERROR";else throw;}continue;}
                if(pending_shots){if(e.code==KEY_X){pending_shots=0;snap=false;notify("BURST CANCELLED");}else notify("X CANCEL CAPTURE");continue;}
                if(o.dynamic&&e.code==KEY_G){enter_gallery();continue;}
                if(creative){try{if(e.code==KEY_X){creative->discard();creative.reset();creative_snap=false;notify("CAPTURE CANCELLED");}else if(e.code==KEY_E||e.code==KEY_6){export_creative();}else notify("FINISH OR X CANCEL");}catch(const std::exception &ex){std::cerr<<"CREATIVE_ERROR "<<ex.what()<<"\n";notify("CREATIVE ACTION FAILED");}continue;}
                if(menu&& (e.code==KEY_ESC||e.code==KEY_0||e.code==KEY_BACKSPACE)){menu=0;continue;}
                if(o.dynamic&&e.code==KEY_N){if(recording_active()||writer.valid()||snap||pending_shots){notify("WAIT FOR CAPTURE");}else{settings.filter=0;save();menu=0;notify("NORMAL LOOK");}continue;}
                if(o.dynamic&&e.code==KEY_L){if(recording_active()||writer.valid()||snap||pending_shots){notify("WAIT FOR CAPTURE");}else{look_selected=unsigned(std::find(cc::look_order.begin(),cc::look_order.end(),settings.filter)-cc::look_order.begin());menu=4;}continue;}
                if(menu==4){if(nav==cc::SettingsKey::Up)look_selected=(look_selected+cc::look_order.size()-1)%cc::look_order.size();else if(nav==cc::SettingsKey::Down)look_selected=(look_selected+1)%cc::look_order.size();else if(e.code==KEY_ENTER||e.code==KEY_6){settings.filter=cc::look_order[look_selected];save();menu=0;}continue;}
                if(o.dynamic&&e.code==KEY_0){if(!recording_active()){mode_selected=unsigned(std::find(cc::main_modes.begin(),cc::main_modes.end(),mode)-cc::main_modes.begin());menu=1;}else notify("STOP RECORDING FIRST");continue;}
                if(o.dynamic&&e.code==KEY_9){if(!recording_active())menu=menu==2?0:2;else notify("STOP RECORDING FIRST");continue;}
                if(menu==2){if(nav==cc::SettingsKey::Up||nav==cc::SettingsKey::Down){selected=cc::settings_move(selected,nav);std::cout<<"SETTINGS_SELECTED "<<selected+1<<"/"<<cc::settings_count<<" key="<<e.code<<"\n";}else if(nav==cc::SettingsKey::Next||nav==cc::SettingsKey::Previous){if(recording_active()||writer.valid()||snap||pending_shots){notify("WAIT FOR CAPTURE");continue;}auto cycle=[&](const auto &a,auto v){auto i=std::find(a.begin(),a.end(),v);size_t j=i==a.end()?0:size_t(i-a.begin());return a[(j+a.size()+(nav==cc::SettingsKey::Previous?-1:1))%a.size()];};auto candidate=settings;switch(selected){case 0:if(cc::creative_mode(mode)){notify("FIXED CREATIVE SIZE");break;}if(mode==cc::Mode::Photo)candidate.size(mode)=cycle(cc::photo_sizes,std::string_view(candidate.size(mode)));else candidate.size(mode)=cycle(cc::movie_sizes,std::string_view(candidate.size(mode)));change(mode,candidate);break;case 1:settings.filter=cc::cycle_filter(settings.filter,nav==cc::SettingsKey::Previous);save();break;case 2:settings.quality=cycle(cc::jpeg_qualities,settings.quality);save();break;case 3:settings.bitrate=cycle(cc::bitrates,settings.bitrate);save();break;case 4:settings.interval=cycle(cc::intervals,settings.interval);active.interval_ms=settings.interval;save();break;case 5:settings.playback=cycle(cc::playback_rates,settings.playback);active.playback_fps=settings.playback;save();break;case 6:{auto b=cycle(cc::brightnesses,settings.brightness);if(brightness(b)){settings.brightness=b;save();}else{notify("BRIGHTNESS ACCESS DENIED");std::cerr<<"BRIGHTNESS_ACCESS_DENIED\n";}break;}case 7:settings.save_original=!settings.save_original;save();break;case 8:settings.strength=cycle(cc::strengths,settings.strength);save();break;case 9:settings.grid=!settings.grid;save();break;case 10:settings.microphone=!settings.microphone;save();break;case 11:settings.timer=cycle(cc::timers,settings.timer);save();break;case 12:settings.burst=cycle(cc::bursts,settings.burst);save();break;case 13:settings.zoom=cycle(cc::zooms,settings.zoom);save();break;case 14:settings.stamp=!settings.stamp;save();break;case 15:if(session.camera->ev_supported()){settings.ev=cycle(cc::ev_indices,settings.ev);save();}else notify("EV NOT SUPPORTED");break;case 16:if(session.camera->wb_supported()){settings.wb=cycle(cc::wb_indices,settings.wb);save();}else notify("WB NOT SUPPORTED");break;case 17:settings.shutter=!settings.shutter;save();break;case 18:settings.audio_profile=(settings.audio_profile+4+(nav==cc::SettingsKey::Previous?-1:1))%4;settings.audio_gain=99;settings.audio_limiter=settings.audio_profile!=0;save();break;case 19:settings.audio_gain=cycle(cc::audio_gains,settings.audio_gain);save();break;case 20:settings.audio_limiter=!settings.audio_limiter;save();break;case 21:settings.playback_volume=cycle(cc::audio_volumes,settings.playback_volume);save();break;case 22:settings.sound_style=(settings.sound_style+4+(nav==cc::SettingsKey::Previous?-1:1))%4;save();break;case 23:settings.sound_volume=cycle(cc::sound_volumes,settings.sound_volume);save();break;case 24:settings.lapse_shutter=!settings.lapse_shutter;save();break;}}continue;}
                auto target_mode=[&]()->std::optional<cc::Mode>{switch(e.code){case KEY_1:return cc::Mode::Photo;case KEY_2:return o.dynamic?cc::Mode::Gif:cc::Mode::Lapse;case KEY_3:return cc::Mode::Video;case KEY_4:return cc::Mode::Lapse;}return {};};
                if(menu==1){if(direction){mode_selected=cc::mode_move(mode_selected,arrow);continue;}if(e.code==KEY_ENTER){if(mode_selected==4){enter_gallery();continue;}if(mode_selected==5){menu=2;continue;}if(mode_selected<cc::main_modes.size()){auto target=cc::main_modes[mode_selected];if(target!=mode||(o.dynamic&&active_size(active)!=settings.size(mode)))change(target,settings);menu=0;}continue;}if(auto target=target_mode()){if(*target!=mode||(o.dynamic&&active_size(active)!=settings.size(mode)))change(*target,settings);menu=0;}continue;}
                if(o.dynamic&&e.code==KEY_5){if(recording_active()||writer.valid()||snap)notify("WAIT FOR CAPTURE");else{settings.filter=cc::cycle_filter(settings.filter);save();}continue;}
                if(auto target=target_mode()){if(*target!=mode||(o.dynamic&&active_size(active)!=settings.size(mode)))change(*target,settings);}
                else if(e.code==KEY_7&&o.dynamic){if(cc::creative_mode(mode)){notify("FIXED CREATIVE SIZE");continue;}auto candidate=settings;candidate.cycle(mode);change(mode,candidate);}
                else if(e.code==KEY_R&&mode==cc::Mode::Lapse&&o.dynamic){if(recording_active()){notify("STOP RECORDING FIRST");continue;}settings.playback=cc::next_value(cc::playback_rates,settings.playback);active.playback_fps=settings.playback;save();notify("PLAYBACK "+std::to_string(settings.playback)+" FPS");}
                else if(e.code==KEY_8&&mode==cc::Mode::Lapse&&o.dynamic){if(recording_active()){notify("STOP RECORDING FIRST");continue;}settings.interval=cc::next_value(cc::intervals,settings.interval);active.interval_ms=settings.interval;active.playback_fps=settings.playback;save();}
                else if(e.code==KEY_6){if(cc::creative_mode(mode)){if(writer.valid()){notify("WAIT FOR EXPORT");continue;}try{creative=std::make_unique<cc::Creative>(o.output,settings.filter,o.rotate,settings.strength);creative_snap=true;creative_due=now();notify("CAPTURE STARTED");cue(cc::Cue::GifStart);}catch(const std::exception &ex){std::cerr<<"CREATIVE_ERROR "<<ex.what()<<"\n";notify("CAPTURE START FAILED");}}else if(mode!=cc::Mode::Photo){auto st=recorder.state();if(st==cc::Recorder::State::Starting||st==cc::Recorder::State::Recording){recorder.stop();std::cout<<"STOP_RECORD_REQUEST key=6 elapsed_s="<<duration_cast<seconds>(now()-record_start).count()<<" captured="<<lapse_samples<<" encoded="<<recorder.encoded()<<"\n";}else if(st!=cc::Recorder::State::Stopping&&!writer.valid())request_record();}else if(!writer.valid()&&!recording_active()){if(o.dynamic){pending_shots=settings.burst;shutter_due=now()+seconds(settings.timer);}else snap=true;}else notify("SHUTTER BUSY");}
            }}if(quit)break;
            if(gallery){gallery->tick();gallery->draw(canvas);display->draw(canvas);std::this_thread::sleep_for(milliseconds(20));continue;}
            if(pending_shots&&!writer.valid()&&now()>=shutter_due)snap=true;
            auto &camera=*session.camera;camera.drain(batch);
            if(batch.empty()){
                if(now()-last>seconds(8)){
                    std::cerr<<"NO_FRAMES for 8 seconds recording="<<recording_active()<<" encoded="<<recorder.encoded()<<"\n";
                    // On a real capture stall, finalize accepted frames before trying one camera restart.
                    // A resumed application is given a fresh watchdog window by APP_LOOP_GAP above.
                    if(o.dynamic&&!camera_recovered&&recording_active()){
                        camera_recovered=true;recorder.stop();recorder.join();session.camera.reset();
                        try{active=open_preferred(session,o,settings,mode);last=period=now();frames=drawn=dropped=0;record_ready=false;notify(recorder.state()==cc::Recorder::State::Failed?"CAPTURE FAILED - PARTIAL KEPT":"CAPTURE STALLED - VIDEO SAVED");std::cerr<<"CAMERA_RECOVERED_AFTER_RECORD_STALL\n";continue;}
                        catch(const std::exception &ex){std::cerr<<"CAMERA_RECOVERY_FAILED "<<ex.what()<<"\n";}
                    }
                    result=2;break;
                }
                std::this_thread::sleep_for(milliseconds(4));continue;
            }
            last=now();if(!got){got=true;first=last;lastshot=last;period=last;std::cout<<"FIRST_FRAME_MS "<<ms(launch)<<"\n";}if(switch_pending){switch_pending=false;std::cout<<"SWITCH_FIRST_FRAME_MS "<<ms(switch_start)<<"\n";}
            if(o.record_seconds&&!auto_started&&now()-first>=seconds(1)){begin_video();auto_started=true;}
            // Do not enqueue frames while hardware is initializing. Start timing
            // from the first ready frame, not the shutter request.
            if(!record_ready&&recorder.state()==cc::Recorder::State::Recording){record_ready=true;record_start=now();std::cout<<"RECORDING_CLOCK_STARTED\n";}
            if(o.record_seconds&&auto_started&&!auto_stopped&&record_ready&&now()-record_start>=seconds(o.record_seconds)){recorder.stop();auto_stopped=true;}
            frames+=batch.size();total+=batch.size();dropped+=batch.size()-1;for(size_t i=0;i+1<batch.size();++i)camera.recycle(batch[i],settings.ev,settings.wb);auto *r=batch.back();
            if(!recording_active()&&o.shots&&shots<o.shots&&!writer.valid()&&now()-lastshot>=seconds(1))snap=true;
            std::unique_ptr<cc::Owned> image,video_frame;auto capture_t=now();bool lapse=mode==cc::Mode::Lapse;
            bool feed_video=record_ready&&recorder.state()==cc::Recorder::State::Recording&&(!lapse||lapse_clock.due(duration_cast<microseconds>(capture_t.time_since_epoch()).count(),int64_t(active.interval_ms)*1000))&&recorder.accepts();
            if(now()>=notice_until)notice.clear();
            const bool fallback_active=o.dynamic&&active_size(active)!=settings.size(mode);
            const std::string ui_notice=pending_shots?(now()<shutter_due?"TIMER "+std::to_string(duration_cast<seconds>(shutter_due-now()).count()+1)+"S X CANCEL":"BURST "+std::to_string(pending_shots)+" LEFT"):notice.empty()&&fallback_active?"LOW MEM / "+active_size(active):notice;
            bool creative_feed=creative&&(creative_snap||now()>=creative_due)&&creative->count<cc::gif_limit;
            if(display||snap||feed_video||creative_feed){camera.read(r,[&](const cc::Yuv &f){if(creative_feed){try{creative->add(cc::zoom_view(f,settings.zoom));creative_snap=false;do{creative_due+=milliseconds(100);}while(creative_due<=now());std::cout<<"CREATIVE_FRAME "<<creative->count<<"\n";}catch(const std::exception &ex){std::cerr<<"CREATIVE_ERROR "<<ex.what()<<" frames="<<creative->dir<<"\n";creative.reset();creative_snap=false;notify("CAPTURE FAILED - FRAMES KEPT");}}if(snap)image=std::make_unique<cc::Owned>(cc::zoom_frame(f,settings.zoom));if(feed_video)video_frame=std::make_unique<cc::Owned>(cc::zoom_frame(f,settings.zoom));if(display){if(menu==1)cc::mode_menu(canvas,mode,mode_selected);else if(menu==4)cc::looks_menu(canvas,look_selected,settings.filter);else if(menu==2){cc::settings_menu(canvas,settings,mode,selected);if(!ui_notice.empty()){canvas.rect(0,canvas.h-42,canvas.w,13,cc::color(17,31,46));canvas.text(8,canvas.h-40,ui_notice,cc::color(111,240,205));}}else draw_ui(canvas,f,o.rotate,mode,snap||writer.valid(),fps,pending_record?cc::Recorder::State::Starting:recorder.state(),active.interval_ms,active.playback_fps,o.dynamic,ui_notice,!pending_record&&record_ready?unsigned(duration_cast<seconds>(now()-record_start).count()):0,pending_record?0:recorder.encoded(),settings.filter,bool(creative),creative_export,creative?creative->count:0,settings.strength,settings.grid,recorder.audio(),settings.zoom,recorder.audio_level());}});}

            if(image){
                const auto &m = r->metadata();
                std::cout << "PHOTO_METADATA";
                if(auto v=m.get(controls::ExposureTime))
                    std::cout << " exposure_us=" << *v;
                if(auto v=m.get(controls::AnalogueGain))
                    std::cout << " analogue_gain=" << *v
                              << " iso_est=" << (*v * 100.0);
                if(auto v=m.get(controls::DigitalGain))
                    std::cout << " digital_gain=" << *v;
                if(auto v=m.get(controls::FrameDuration))
                    std::cout << " frame_us=" << *v;
                std::cout << "\\n";
            }
            camera.recycle(r,settings.ev,settings.wb);batch.clear();if(creative&&creative->count>=cc::gif_limit)export_creative();if(video_frame){bool queued=recorder.submit(std::move(video_frame),duration_cast<microseconds>(capture_t.time_since_epoch()).count());if(lapse&&queued){std::cout<<"LAPSE_SAMPLE "<<++lapse_samples<<" elapsed_s="<<duration_cast<seconds>(capture_t-record_start).count()<<" encoded="<<recorder.encoded()<<" COPY_MS "<<ms(capture_t)<<"\n";if(settings.lapse_shutter)cue(cc::Cue::LapseFrame);}}if(display){display->draw(canvas);++drawn;}
            if(image){cue(cc::Cue::Photo);snap=false;if(pending_shots){--pending_shots;shutter_due=now()+milliseconds(120);}++shots;lastshot=now();std::cout<<"SNAPSHOT_COPY_MS "<<ms(capture_t)<<"\n";fs::create_directories(o.output);auto name=fs::path(o.output)/("CCN_"+std::to_string(duration_cast<microseconds>(system_clock::now().time_since_epoch()).count())+"_"+std::to_string(shots)+".jpg");writer=std::async(std::launch::async,[im=std::move(image),name,rotate=o.rotate,capture_t,filter=settings.filter,quality=settings.quality,original=o.dynamic&&settings.save_original,strength=settings.strength,stamp=settings.stamp](){auto saved=cc::save_photo(*im,name,rotate,quality,filter,original,strength,stamp);std::cout<<"JPEG_SAVED_MS "<<ms(capture_t)<<" "<<saved.string()<<"\n";});}
            if(now()-period>=seconds(2)){double elapsed=duration<double>(now()-period).count();fps=frames/elapsed;std::cout<<"FPS "<<fps<<" DISPLAY_FPS "<<drawn/elapsed<<" DROPPED "<<dropped<<" TOTAL "<<total<<"\n";period=now();frames=drawn=dropped=0;}
        }
        if(recording_active()){std::cerr<<"APP_EXIT_DURING_RECORDING encoded="<<recorder.encoded()<<" result="<<result<<" signal="<<exit_signal<<"\n";}
        if(creative){std::cout<<"UNEXPORTED_FRAMES_RETAINED "<<creative->dir<<"\n";}gallery.reset();recorder.stop();session.camera.reset();recorder.join();log_cma("AFTER_SHUTDOWN");if(o.dynamic)flush_settings();if(recorder.state()==cc::Recorder::State::Failed||(o.record_seconds&&(!auto_started||!auto_stopped)))result=3;if(writer.valid())writer.get();std::cout<<"STOP total_frames="<<total<<" snapshots="<<shots<<"\n";return result?result:(!got||shots<o.shots?2:0);
    }catch(const std::exception &e){std::cerr<<"ERROR "<<e.what()<<"\n";return 1;}
}
