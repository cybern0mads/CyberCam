#include "recorder.hpp"
#include "video_core.hpp"
#include "presets.hpp"
#include "filters.hpp"
#include "video_filters.hpp"
#include "native_audio.hpp"
#include "packet_writer.hpp"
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
    std::unique_ptr<PacketWriter> writer;std::function<void()> on_header;AVRational mux_time_base{};int mux_stream_index=0;
    bool header=false;int64_t last_pts=AV_NOPTS_VALUE,last_delta=0;unsigned packets=0,frames=0;std::string temp;
    ~Mux(){writer.reset();av_packet_free(&pending);av_packet_free(&packet);av_frame_free(&frame);avcodec_free_context(&enc);if(fmt){if(fmt->pb)avio_closep(&fmt->pb);avformat_free_context(fmt);} }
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
    void write_pending(int64_t duration){pending->duration=std::max<int64_t>(1,duration);av_packet_rescale_ts(pending,enc->time_base,mux_time_base);pending->stream_index=mux_stream_index;writer->submit(pending);av_packet_unref(pending);++packets;}
    void output(){


        // Identify Annex-B H264 configuration-only packets.
        auto prefix = [&](size_t i) -> size_t {
            const auto *d = packet->data;
            size_t n = packet->size;
            if(i+4<=n && d[i]==0 && d[i+1]==0 &&
               d[i+2]==0 && d[i+3]==1) return 4;
            if(i+3<=n && d[i]==0 && d[i+1]==0 &&
               d[i+2]==1) return 3;
            return 0;
        };

        bool config_only = true;
        bool found_nal = false;
        size_t pos = 0;

        while(pos < size_t(packet->size)) {
            size_t n = prefix(pos);
            if(!n) {
                if(packet->data[pos] != 0)
                    config_only = false;
                ++pos;
                continue;
            }

            size_t begin = pos+n;
            size_t end = begin;

            while(end < size_t(packet->size) && !prefix(end))
                ++end;

            if(begin < end) {
                unsigned type = packet->data[begin] & 31;
                found_nal = true;


                if(type != 7 && type != 8)
                    config_only = false;
            } else {
                config_only = false;
            }

            pos = end;
        }

        if(found_nal && config_only) {
            auto headers = avc_headers(packet->data, packet->size);

            if(headers.empty())
                throw std::runtime_error(
                    "Incomplete standalone H264 configuration");

            auto *cp = stream->codecpar;

            if(cp->extradata_size == 0 && !header) {
                cp->extradata = static_cast<uint8_t*>(
                    av_mallocz(headers.size() +
                               AV_INPUT_BUFFER_PADDING_SIZE));

                if(!cp->extradata)
                    throw std::bad_alloc();

                std::copy(headers.begin(), headers.end(),
                          cp->extradata);

                cp->extradata_size = int(headers.size());

            } else if(
                cp->extradata_size != int(headers.size()) ||
                !std::equal(headers.begin(), headers.end(),
                            cp->extradata)) {

                throw std::runtime_error(
                    "Unexpected H264 configuration change");
            }

            std::cout << "H264_CONFIG_ONLY bytes="
                      << packet->size
                      << " pts=" << packet->pts
                      << " skipped_frame_count=1\n";

            av_packet_unref(packet);
            return;
        }

        if(!header){std::cout<<"FIRST_H264_PACKET\n";if(!stream->codecpar->extradata_size){auto h=avc_headers(packet->data,packet->size);if(h.empty())throw std::runtime_error("first H264 packet missing SPS/PPS");stream->codecpar->extradata=static_cast<uint8_t*>(av_mallocz(h.size()+AV_INPUT_BUFFER_PADDING_SIZE));if(!stream->codecpar->extradata)throw std::bad_alloc();std::copy(h.begin(),h.end(),stream->codecpar->extradata);stream->codecpar->extradata_size=int(h.size());}avcheck(avformat_write_header(fmt,nullptr),"write MP4 header");mux_time_base=stream->time_base;mux_stream_index=stream->index;if(on_header)on_header();writer=std::make_unique<PacketWriter>(fmt);header=true;}
        if(packet->pts==AV_NOPTS_VALUE)throw std::runtime_error("encoder returned missing PTS");
        if(packet->dts==AV_NOPTS_VALUE)packet->dts=packet->pts;
        if(last_pts!=AV_NOPTS_VALUE){if(packet->pts<=last_pts)throw std::runtime_error("non-monotonic H264 timestamp");last_delta=packet->pts-last_pts;write_pending(last_delta);}
        last_pts=packet->pts;av_packet_move_ref(pending,packet);
    }
    int receive(){for(;;){int r=avcodec_receive_packet(enc,packet);if(r==AVERROR(EAGAIN)||r==AVERROR_EOF)return r;avcheck(r,"receive hardware packet");output();}}
    void push(const Owned &owned,bool rotate,int64_t pts){auto f=owned.view();check(f);avcheck(av_frame_make_writable(frame),"encoder frame writable");video_plane(f.y,f.w,f.h,frame->data[0],frame->linesize[0],rotate,true);video_plane(f.u,f.w/2,f.h/2,frame->data[1],frame->linesize[1],rotate,false);video_plane(f.v,f.w/2,f.h/2,frame->data[2],frame->linesize[2],rotate,false);frame->pts=pts;
        int r=avcodec_send_frame(enc,frame);if(r==AVERROR(EAGAIN)){receive();r=avcodec_send_frame(enc,frame);}avcheck(r,"send hardware frame");++frames;receive();}
    void finish_video(){int r=avcodec_send_frame(enc,nullptr);if(r==AVERROR(EAGAIN)){receive();r=avcodec_send_frame(enc,nullptr);}if(r!=AVERROR_EOF)avcheck(r,"flush encoder");if(receive()!=AVERROR_EOF)throw std::runtime_error("encoder did not finish draining");if(!header||last_pts==AV_NOPTS_VALUE)throw std::runtime_error("no H264 packets");write_pending(last_delta);if(packets!=frames)throw std::runtime_error("encoded packet/frame count mismatch");}
    void finish(NativeAAC *aac,NativeMic *mic,int64_t base){if(aac&&mic){aac->drain(*mic,base,audio_sample_index(last_pts+last_delta),true);aac->flush();}auto stats=writer->finish();if(stats.written!=packets+(aac?aac->packets:0))throw std::runtime_error("MP4 writer packet count mismatch");std::cout<<"MUX_WRITER capacity_bytes="<<PacketWriter::max_bytes<<" capacity_packets="<<PacketWriter::max_packets<<" peak_bytes="<<stats.peak_bytes<<" peak_packets="<<stats.peak_items<<" written="<<stats.written<<" write_max_ms="<<stats.write_max_ms<<" submit_max_ms="<<stats.submit_max_ms<<"\n";avcheck(av_write_trailer(fmt),"finalize MP4");avcheck(avio_closep(&fmt->pb),"close MP4");}
};
}
Recorder::~Recorder(){stop();join();}
void Recorder::join(){if(thread_.joinable())thread_.join();}
void Recorder::start(unsigned w,unsigned h,unsigned fps,bool rotate,const std::filesystem::path &path,bool timelapse,unsigned filter,unsigned bitrate,unsigned strength,bool microphone,unsigned profile,unsigned gain,bool limiter){
    if(state()!=State::Idle&&state()!=State::Failed)throw std::runtime_error("recording already active");
    join();{std::lock_guard lock(mutex_);queue_capacity_=video_queue_capacity();queue_.clear();queue_peak_=0;stop_=false;dropped_=0;encoded_=0;audio_level_=0;audio_=microphone&&!timelapse?Audio::Starting:Audio::Off;state_=State::Starting;}try{thread_=std::thread(&Recorder::run,this,w,h,fps,rotate,path,timelapse,filter,bitrate,strength,microphone,profile,gain,limiter);}catch(...){state_=State::Failed;throw;}
}
void Recorder::stop(){std::lock_guard lock(mutex_);if(state()==State::Starting||state()==State::Recording){std::cout<<"RECORDER_STOP encoded="<<encoded_.load()<<"\n";stop_=true;state_=State::Stopping;cv_.notify_all();}}
bool Recorder::accepts(){std::lock_guard lock(mutex_);if(state()!=State::Recording)return false;if(queue_.size()>=queue_capacity_){++dropped_;return false;}return true;}
bool Recorder::submit(std::unique_ptr<Owned> frame,int64_t timestamp_us){std::lock_guard lock(mutex_);if(state()!=State::Recording)return false;if(queue_.size()>=queue_capacity_){++dropped_;return false;}queue_.push_back({std::move(frame),timestamp_us});queue_peak_=std::max(queue_peak_,unsigned(queue_.size()));cv_.notify_one();return true;}
void Recorder::run(unsigned w,unsigned h,unsigned fps,bool rotate,std::filesystem::path path,bool timelapse,unsigned filter,unsigned bitrate,unsigned strength,bool microphone,unsigned profile,unsigned gain,bool limiter){auto start=Clock::now();std::string temp=path.string()+".partial.XXXXXX";int fd=mkstemp(temp.data());if(fd<0){std::cerr<<"VIDEO_ERROR cannot create temporary file\n";state_=State::Failed;return;}close(fd);
    try{
        Mux mux;mux.open(w,h,fps,temp,bitrate);
        std::unique_ptr<NativeMic> mic;std::unique_ptr<NativeAAC> aac;
        if(microphone&&!timelapse){
            auto began=Clock::now();
            try{
                mic=std::make_unique<NativeMic>();
                auto deadline=Clock::now()+std::chrono::milliseconds(1500);
                while(!mic->ready&&!mic->failed&&Clock::now()<deadline){
                    {std::lock_guard lock(mutex_);if(stop_)break;}
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                if(!mic->ready||mic->failed)throw std::runtime_error("microphone readiness timeout or failure");
            }catch(const std::exception &e){std::cerr<<"AUDIO_UNAVAILABLE "<<e.what()<<"; video only\n";mic.reset();audio_=Audio::Unavailable;}
            if(mic){
                // Audio stream must exist before the first H264 packet writes the MP4 header.
                try{aac=std::make_unique<NativeAAC>(mux.fmt,profile,gain,limiter);audio_=Audio::Active;std::cout<<"MIC_ACTIVE startup_ms="<<elapsed(began)<<" gain_db="<<effective_gain(profile,gain)<<"\n";}catch(const std::exception &e){if(mux.fmt->nb_streams!=1)throw;mic.reset();audio_=Audio::Unavailable;std::cerr<<"AUDIO_UNAVAILABLE "<<e.what()<<"; video only\n";}
            }
        }
        if(aac)mux.on_header=[&]{aac->set_packet_sink([&](const AVPacket *p){mux.writer->submit(p);});};
        {std::lock_guard lock(mutex_);if(!stop_)state_=State::Recording;}
        std::cout<<"ENCODER_READY_MS "<<elapsed(start)<<"\n";
        int64_t base=-1,prev=-1;double filter_sum=0,filter_max=0,encode_sum=0,encode_max=0,audio_drain_max=0,worker_max=0,worker_peak_cpu_ms=0;int64_t input_gap_max_us=0,last_input_us=-1;
        for(;;){
            Item item;{std::unique_lock lock(mutex_);cv_.wait(lock,[&]{return stop_||!queue_.empty();});if(queue_.empty()&&stop_)break;item=std::move(queue_.front());queue_.pop_front();}
            auto worker_start=Clock::now();auto cpu_start=thread_cpu_ms();
            if(last_input_us>=0)input_gap_max_us=std::max(input_gap_max_us,item.us-last_input_us);
            last_input_us=item.us;
            if(base<0){base=item.us;if(mic)std::cout<<"MIC_FIRST_OFFSET_US "<<mic->first_us-base<<"\n";}
            int64_t pts=timelapse?lapse_pts(mux.frames,fps):std::max(prev+1,item.us-base);prev=pts;
            auto ft=Clock::now();if(timelapse)apply_strength(*item.frame,filter,strength);else apply_video_strength(*item.frame,filter,strength);auto fm=elapsed(ft);filter_sum+=fm;filter_max=std::max(filter_max,fm);
            auto et=Clock::now();mux.push(*item.frame,rotate,pts);encoded_=mux.packets+(mux.last_pts!=AV_NOPTS_VALUE?1u:0u);auto em=elapsed(et);encode_sum+=em;encode_max=std::max(encode_max,em);
            if(aac&&mux.header){auto at=Clock::now();aac->drain(*mic,base,audio_sample_index(std::max<int64_t>(0,mux.last_pts)),false);audio_drain_max=std::max(audio_drain_max,elapsed(at));audio_level_=aac->level;if(mic->failed)audio_=Audio::Unavailable;}
            auto worker_ms=elapsed(worker_start);auto cpu_end=thread_cpu_ms();if(worker_ms>worker_max){worker_max=worker_ms;worker_peak_cpu_ms=cpu_start>=0&&cpu_end>=0?cpu_end-cpu_start:-1;}
        }
        audio_level_=0;
        if(!mux.frames){if(mic)mic->stop();unlink(temp.c_str());std::cout<<"RECORD_CANCELLED_NO_FRAMES\n";state_=State::Idle;return;}
        std::cout<<"PROFILE look="<<filter_names.at(filter)<<" filter_avg_ms="<<filter_sum/mux.frames<<" filter_max_ms="<<filter_max<<" encode_avg_ms="<<encode_sum/mux.frames<<"\n";
        {std::lock_guard lock(mutex_);std::cout<<"QUEUE_DIAGNOSTICS capacity="<<queue_capacity_<<" peak="<<queue_peak_<<" encode_max_ms="<<encode_max<<" audio_drain_max_ms="<<audio_drain_max<<" worker_max_ms="<<worker_max<<"\n";}
        std::cout<<"SCHED_DIAGNOSTICS worker_peak_cpu_ms="<<worker_peak_cpu_ms<<" accepted_input_gap_max_ms="<<input_gap_max_us/1000.0<<"\n";
        auto end=Clock::now();
        // Flush H264 while ALSA is still running: the final packet can change last_delta.
        mux.finish_video();encoded_=mux.packets;
        if(mic){
            const auto target=audio_source_end(base,mic->first_us.load(),mux.last_pts+mux.last_delta);
            auto deadline=Clock::now()+std::chrono::milliseconds(audio_tail_wait_ms);
            while(!mic->failed&&aac->samples<audio_sample_index(mux.last_pts+mux.last_delta)&&mic->available_end()<target&&Clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(5));
            std::cout<<"AUDIO_TAIL target="<<target<<" available="<<mic->available_end()<<" wait_ms="<<elapsed(end)<<"\n";
            mic->stop();
            std::cout<<"MIC_CAPTURE_TIMING read_gap_max_ms="<<mic->read_gap_max_us/1000.0<<" backlog_max_frames="<<mic->backlog_max_frames<<"\n";
        }
        const size_t missing_before_finish=aac?aac->missing:0;
        mux.finish(aac.get(),mic.get(),base);
        if(aac)std::cout<<"AUDIO_STAGE_TIMING live_blocks_max="<<aac->live_blocks_max<<" block_max_ms="<<aac->block_max_ms<<" enqueue_max_ms="<<aac->mux_max_ms<<"\n";
        if(aac)std::cout<<"AUDIO_DIAGNOSTICS missing_before_finish="<<missing_before_finish<<" missing_during_finish="<<aac->missing-missing_before_finish<<"\n";
        if(mic){std::cout<<"AUDIO_MUXED samples="<<aac->samples<<" packets="<<aac->packets<<" missing_samples="<<aac->missing<<" dropped_samples="<<mic->dropped<<" xruns="<<mic->xruns<<"\n";if(mic->failed||aac->missing||mic->dropped||mic->xruns){std::cerr<<"AUDIO_WARNING gaps or capture failure; video preserved\n";audio_=Audio::Unavailable;}}
        if(link(temp.c_str(),path.c_str())<0)throw std::runtime_error("publish MP4 failed");
        unlink(temp.c_str());std::cout<<(timelapse?"TIMELAPSE_SAVED frames=":"MP4_SAVED frames=")<<mux.frames<<" elapsed_s="<<elapsed(start)/1000.0<<" playback_s="<<(timelapse?double(mux.frames)/fps:double(mux.last_pts+mux.last_delta)/1000000.0)<<" packets="<<mux.packets<<" queue_drops="<<dropped()<<" FINALIZE_MS "<<elapsed(end)<<" "<<path.string()<<"\n";state_=State::Idle;
    }catch(const std::exception &e){std::cerr<<"VIDEO_ERROR "<<e.what()<<" partial="<<temp<<"\n";std::lock_guard lock(mutex_);queue_.clear();state_=State::Failed;}
}
}
