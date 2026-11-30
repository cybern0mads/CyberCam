#include "recorder.hpp"
#include "video_core.hpp"
#include "presets.hpp"
#include "filters.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
}
#include <iostream>
#include <unistd.h>
#include <limits>
#include <cerrno>
namespace cc {
namespace {
using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
void avcheck(int n,const char *what){if(n<0){char msg[AV_ERROR_MAX_STRING_SIZE]{};av_strerror(n,msg,sizeof(msg));throw std::runtime_error(std::string(what)+": "+msg);}}
struct Mux {
    AVCodecContext *enc=nullptr;AVFormatContext *fmt=nullptr;AVFrame *frame=nullptr;AVPacket *packet=nullptr,*pending=nullptr;AVStream *stream=nullptr;
    bool header=false;int64_t last_pts=AV_NOPTS_VALUE,last_delta=0;unsigned packets=0,frames=0;std::string temp;
    ~Mux(){av_packet_free(&pending);av_packet_free(&packet);av_frame_free(&frame);avcodec_free_context(&enc);if(fmt){if(fmt->pb)avio_closep(&fmt->pb);avformat_free_context(fmt);} }
    void open(unsigned w,unsigned h,unsigned fps,const std::string &p,unsigned bitrate){
        temp=p;const auto *codec=avcodec_find_encoder_by_name("h264_v4l2m2m");if(!codec)throw std::runtime_error("hardware h264_v4l2m2m unavailable");
        enc=avcodec_alloc_context3(codec);if(!enc)throw std::bad_alloc();enc->width=w;enc->height=h;enc->pix_fmt=AV_PIX_FMT_YUV420P;
        enc->time_base={1,1000000};enc->framerate={int(fps),1};const auto *preset=find_preset(w,h);if(!preset||!preset->bitrate)throw std::runtime_error("unsupported video size");enc->bit_rate=bitrate?bitrate:preset->bitrate;enc->gop_size=int(fps);enc->max_b_frames=0;
        enc->color_range=AVCOL_RANGE_MPEG;enc->colorspace=AVCOL_SPC_SMPTE170M;enc->color_primaries=AVCOL_PRI_SMPTE170M;enc->color_trc=AVCOL_TRC_SMPTE170M;
        // Keep joined in-band H.264 headers; MP4 parameters are established from first packet if needed.
        avcheck(av_opt_set_int(enc->priv_data,"num_output_buffers",4,0),"set encoder input buffers");
        avcheck(av_opt_set_int(enc->priv_data,"num_capture_buffers",8,0),"set encoder output buffers");
        std::cout<<"ENCODER_CONFIG "<<w<<"x"<<h<<" fps="<<fps<<" bitrate="<<enc->bit_rate<<"\n";
        avcheck(avcodec_open2(enc,codec,nullptr),"open hardware encoder");
        if(enc->width!=int(w)||enc->height!=int(h))throw std::runtime_error("encoder changed requested resolution");
        avcheck(avformat_alloc_output_context2(&fmt,nullptr,"mp4",temp.c_str()),"allocate MP4");if(!fmt)throw std::bad_alloc();
        stream=avformat_new_stream(fmt,nullptr);if(!stream)throw std::bad_alloc();stream->time_base=enc->time_base;stream->avg_frame_rate=enc->framerate;
        avcheck(avcodec_parameters_from_context(stream->codecpar,enc),"copy codec parameters");
        avcheck(avio_open(&fmt->pb,temp.c_str(),AVIO_FLAG_WRITE),"open MP4 output");
        frame=av_frame_alloc();packet=av_packet_alloc();pending=av_packet_alloc();if(!frame||!packet||!pending)throw std::bad_alloc();
        frame->format=enc->pix_fmt;frame->width=w;frame->height=h;frame->color_range=enc->color_range;frame->colorspace=enc->colorspace;frame->color_primaries=enc->color_primaries;frame->color_trc=enc->color_trc;
        avcheck(av_frame_get_buffer(frame,32),"allocate encoder frame");last_delta=1000000/fps;
    }
    void write_pending(int64_t duration){pending->duration=std::max<int64_t>(1,duration);av_packet_rescale_ts(pending,enc->time_base,stream->time_base);pending->stream_index=stream->index;avcheck(av_interleaved_write_frame(fmt,pending),"write MP4 packet");av_packet_unref(pending);++packets;}
    void output(){
        if(!header){std::cout<<"FIRST_H264_PACKET\n";if(!stream->codecpar->extradata_size){auto h=avc_headers(packet->data,packet->size);if(h.empty())throw std::runtime_error("first H264 packet missing SPS/PPS");stream->codecpar->extradata=static_cast<uint8_t*>(av_mallocz(h.size()+AV_INPUT_BUFFER_PADDING_SIZE));if(!stream->codecpar->extradata)throw std::bad_alloc();std::copy(h.begin(),h.end(),stream->codecpar->extradata);stream->codecpar->extradata_size=int(h.size());}avcheck(avformat_write_header(fmt,nullptr),"write MP4 header");header=true;}
        if(packet->pts==AV_NOPTS_VALUE)throw std::runtime_error("encoder returned missing PTS");
        if(packet->dts==AV_NOPTS_VALUE)packet->dts=packet->pts;
        if(last_pts!=AV_NOPTS_VALUE){if(packet->pts<=last_pts)throw std::runtime_error("non-monotonic H264 timestamp");last_delta=packet->pts-last_pts;write_pending(last_delta);}
        last_pts=packet->pts;av_packet_move_ref(pending,packet);
    }
    int receive(){for(;;){int r=avcodec_receive_packet(enc,packet);if(r==AVERROR(EAGAIN)||r==AVERROR_EOF)return r;avcheck(r,"receive hardware packet");output();}}
    void push(const Owned &owned,bool rotate,int64_t pts){auto f=owned.view();check(f);avcheck(av_frame_make_writable(frame),"encoder frame writable");video_plane(f.y,f.w,f.h,frame->data[0],frame->linesize[0],rotate,true);video_plane(f.u,f.w/2,f.h/2,frame->data[1],frame->linesize[1],rotate,false);video_plane(f.v,f.w/2,f.h/2,frame->data[2],frame->linesize[2],rotate,false);frame->pts=pts;int r=avcodec_send_frame(enc,frame);if(r==AVERROR(EAGAIN)){receive();r=avcodec_send_frame(enc,frame);}avcheck(r,"send hardware frame");++frames;receive();}
    void finish(){int r=avcodec_send_frame(enc,nullptr);if(r==AVERROR(EAGAIN)){receive();r=avcodec_send_frame(enc,nullptr);}if(r!=AVERROR_EOF)avcheck(r,"flush encoder");if(receive()!=AVERROR_EOF)throw std::runtime_error("encoder did not finish draining");if(!header||last_pts==AV_NOPTS_VALUE)throw std::runtime_error("no H264 packets");write_pending(last_delta);if(packets!=frames)throw std::runtime_error("encoded packet/frame count mismatch");avcheck(av_write_trailer(fmt),"finalize MP4");avcheck(avio_closep(&fmt->pb),"close MP4");}
};
}
Recorder::~Recorder(){stop();join();}
void Recorder::join(){if(thread_.joinable())thread_.join();}
void Recorder::start(unsigned w,unsigned h,unsigned fps,bool rotate,const std::filesystem::path &path,bool timelapse,unsigned filter,unsigned bitrate){
    if(state()!=State::Idle&&state()!=State::Failed)throw std::runtime_error("recording already active");
    join();{std::lock_guard lock(mutex_);queue_.clear();stop_=false;dropped_=0;state_=State::Starting;}try{thread_=std::thread(&Recorder::run,this,w,h,fps,rotate,path,timelapse,filter,bitrate);}catch(...){state_=State::Failed;throw;}
}
void Recorder::stop(){std::lock_guard lock(mutex_);if(state()==State::Starting||state()==State::Recording){stop_=true;state_=State::Stopping;cv_.notify_all();}}
bool Recorder::accepts(){std::lock_guard lock(mutex_);if(state()!=State::Recording)return false;if(queue_.size()>=3){++dropped_;return false;}return true;}
void Recorder::submit(std::unique_ptr<Owned> frame,int64_t timestamp_us){std::lock_guard lock(mutex_);if(state()!=State::Recording)return;if(queue_.size()>=3){++dropped_;return;}queue_.push_back({std::move(frame),timestamp_us});cv_.notify_one();}
void Recorder::run(unsigned w,unsigned h,unsigned fps,bool rotate,std::filesystem::path path,bool timelapse,unsigned filter,unsigned bitrate){auto start=Clock::now();std::string temp=path.string()+".partial.XXXXXX";int fd=mkstemp(temp.data());if(fd<0){std::cerr<<"VIDEO_ERROR cannot create temporary file\n";state_=State::Failed;return;}close(fd);
    try{Mux mux;mux.open(w,h,fps,temp,bitrate);{std::lock_guard lock(mutex_);if(!stop_)state_=State::Recording;}std::cout<<"ENCODER_READY_MS "<<elapsed(start)<<"\n";int64_t base=-1,prev=-1;double filter_sum=0,filter_max=0,encode_sum=0;
        for(;;){Item item;{std::unique_lock lock(mutex_);cv_.wait(lock,[&]{return stop_||!queue_.empty();});if(queue_.empty()&&stop_)break;item=std::move(queue_.front());queue_.pop_front();}if(base<0)base=item.us;int64_t pts=timelapse?lapse_pts(mux.frames,fps):std::max(prev+1,item.us-base);prev=pts;auto ft=Clock::now();apply_filter(*item.frame,filter);auto fm=elapsed(ft);filter_sum+=fm;filter_max=std::max(filter_max,fm);auto et=Clock::now();mux.push(*item.frame,rotate,pts);encode_sum+=elapsed(et);}
        if(!mux.frames){unlink(temp.c_str());std::cout<<"RECORD_CANCELLED_NO_FRAMES\n";state_=State::Idle;return;}std::cout<<"PROFILE look="<<filter_names.at(filter)<<" filter_avg_ms="<<filter_sum/mux.frames<<" filter_max_ms="<<filter_max<<" encode_avg_ms="<<encode_sum/mux.frames<<"\n";auto end=Clock::now();mux.finish();if(link(temp.c_str(),path.c_str())<0)throw std::runtime_error("publish MP4 failed");unlink(temp.c_str());std::cout<<(timelapse?"TIMELAPSE_SAVED frames=":"MP4_SAVED frames=")<<mux.frames<<" packets="<<mux.packets<<" queue_drops="<<dropped()<<" FINALIZE_MS "<<elapsed(end)<<" "<<path.string()<<"\n";state_=State::Idle;
    }catch(const std::exception &e){std::cerr<<"VIDEO_ERROR "<<e.what()<<" partial="<<temp<<"\n";std::lock_guard lock(mutex_);queue_.clear();state_=State::Failed;}
}
}
